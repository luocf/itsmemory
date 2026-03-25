#include "engine/engram_lifecycle/emu_generator.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <sstream>

#include "common/logger.h"

namespace neuromem {

EmuGenerator::EmuGenerator(const Config& config) : config_(config) {}

EventMemoryUnit EmuGenerator::generate(const FilteredUco& uco,
                                        const Fingerprint& fingerprint,
                                        const UnifiedContextObject& fullUco) {
    EventMemoryUnit emu;

    emu.emuId = generateEmuId();
    emu.timestamp = uco.timestamp;
    emu.tripChainId = uco.tripChainId;
    emu.userId = uco.userId;
    emu.eventType = uco.parsedAction;
    emu.contextFingerprint = fingerprint;
    emu.rawText = uco.rawText;
    emu.state = MemoryState::EMU_CREATED;
    emu.accessCount = 0;
    emu.createdTime = uco.timestamp;
    emu.lastAccessTime = uco.timestamp;

    // Build sub-structures
    emu.contextSnapshot = buildContextSnapshot(fullUco);
    emu.action = buildActionRecord(uco, fullUco);
    emu.engramStrength = computeInitialStrength(uco, fullUco);
    emu.embedding = computeEmbedding(uco, fullUco);

    NM_LOG_INFO("EMU generated: id=%s, type=%s, strength=%.3f",
                emu.emuId.c_str(),
                parsedActionToString(emu.eventType).c_str(),
                emu.engramStrength);

    NM_AUDIT("EMU_CREATED", "id=" + emu.emuId +
             " type=" + parsedActionToString(emu.eventType) +
             " strength=" + std::to_string(emu.engramStrength));

    return emu;
}

EmuId EmuGenerator::generateEmuId() {
    // Format: emu_{timestamp_ms}_{random_hex}
    auto now = std::chrono::system_clock::now();
    auto epochMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count();

    static std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<uint32_t> dist(0, 0xFFFFFFFF);
    uint32_t randomPart = dist(rng);

    char idBuf[64];
    snprintf(idBuf, sizeof(idBuf), "emu_%lld_%08x",
             static_cast<long long>(epochMs), randomPart);
    return std::string(idBuf);
}

Strength EmuGenerator::computeInitialStrength(const FilteredUco& uco,
                                               const UnifiedContextObject& fullUco) const {
    // S₀ = base(action_type) + emotion_boost + stress_boost
    float baseStrength = 0.5f;

    // Determine base strength by action source
    bool isUserInitiated = !uco.recentInteractions.empty() &&
                           uco.recentInteractions.back().userInitiated;
    bool isAccepted = !uco.recentInteractions.empty() &&
                      uco.recentInteractions.back().userAccepted;

    if (isUserInitiated) {
        baseStrength = config_.engramLifecycle.initialStrengthUserAction;
    } else if (isAccepted) {
        baseStrength = config_.engramLifecycle.initialStrengthSystemAccepted;
    } else if (uco.parsedAction == ParsedAction::VOICE_COMMAND) {
        baseStrength = config_.engramLifecycle.initialStrengthDialogMention;
    } else if (uco.parsedAction == ParsedAction::SYSTEM_ALERT) {
        baseStrength = config_.engramLifecycle.initialStrengthSystemEvent;
    } else {
        baseStrength = config_.engramLifecycle.initialStrengthVisualEvent;
    }

    // Emotion boost: frustrated/angry → +0.1
    float emotionBoost = 0.0f;
    if (fullUco.driverMood == DriverMood::FRUSTRATED ||
        fullUco.driverMood == DriverMood::ANGRY) {
        emotionBoost = config_.engramLifecycle.emotionBoost;
    }

    // Stress boost: high stress → +0.05
    float stressBoost = 0.0f;
    if (fullUco.stressLevel > 0.7f) {
        stressBoost = config_.engramLifecycle.stressBoost;
    }

    float totalStrength = std::min(1.0f, baseStrength + emotionBoost + stressBoost);

    NM_LOG_DEBUG("Initial strength: base=%.3f + emotion=%.3f + stress=%.3f = %.3f",
                 baseStrength, emotionBoost, stressBoost, totalStrength);

    return totalStrength;
}

ContextSnapshot EmuGenerator::buildContextSnapshot(const UnifiedContextObject& fullUco) const {
    ContextSnapshot snapshot;
    snapshot.locationCluster = fullUco.geoCluster;
    snapshot.timeBin = fullUco.timeOfDay;
    snapshot.cabinTemperatureCelsius = fullUco.cabinTemperatureCelsius;
    snapshot.passengerCount = static_cast<int32_t>(fullUco.passengers.size());
    if (snapshot.passengerCount == 0) snapshot.passengerCount = 1; // At least driver
    snapshot.driverMood = fullUco.driverMood;
    snapshot.stressLevel = fullUco.stressLevel;
    snapshot.lightLevel = fullUco.lightLevel;
    return snapshot;
}

ActionRecord EmuGenerator::buildActionRecord(const FilteredUco& uco,
                                              const UnifiedContextObject& fullUco) const {
    ActionRecord record;
    record.actionType = parsedActionToString(uco.parsedAction);
    record.timestamp = uco.timestamp;

    // Determine if user-initiated and accepted from recent interactions
    if (!fullUco.recentInteractions.empty()) {
        const auto& lastInteraction = fullUco.recentInteractions.back();
        record.userInitiated = lastInteraction.userInitiated;
        record.userAccepted = lastInteraction.userAccepted;
        record.value = lastInteraction.value;
    } else {
        record.userInitiated = true;
        record.userAccepted = true;
        // Default value based on action type
        if (uco.parsedAction == ParsedAction::CLIMATE_ADJUST &&
            uco.cabinTemperatureCelsius.has_value()) {
            record.value = uco.cabinTemperatureCelsius.value();
        } else {
            record.value = uco.rawText;
        }
    }

    return record;
}

std::vector<float> EmuGenerator::computeEmbedding(const FilteredUco& uco,
                                                    const UnifiedContextObject& fullUco) const {
    // Generate 64-dimensional embedding vector for FAISS indexing
    // Uses a deterministic feature extraction approach:
    // - Dimensions 0-11: One-hot action type (12 categories)
    // - Dimensions 12-15: Time bin (4 bins)
    // - Dimensions 16-18: Day type (3 types)
    // - Dimensions 19-24: Driver mood (6 states)
    // - Dimensions 25-27: Light level (3 levels)
    // - Dimensions 28-33: Scene type indicators
    // - Dimensions 34-39: Continuous features (temp, humidity, speed, stress, fatigue, soc)
    // - Dimensions 40-63: Text hash features (bag-of-characters hash)

    std::vector<float> embedding(64, 0.0f);

    // Action type one-hot (dims 0-11)
    int actionIdx = static_cast<int>(uco.parsedAction);
    if (actionIdx >= 0 && actionIdx < 12) {
        embedding[actionIdx] = 1.0f;
    }

    // Time bin one-hot (dims 12-15)
    int timeBinIdx = static_cast<int>(fullUco.timeOfDay);
    if (timeBinIdx >= 0 && timeBinIdx < 4) {
        embedding[12 + timeBinIdx] = 1.0f;
    }

    // Day type one-hot (dims 16-18)
    int dayTypeIdx = static_cast<int>(fullUco.dayOfWeek);
    if (dayTypeIdx >= 0 && dayTypeIdx < 3) {
        embedding[16 + dayTypeIdx] = 1.0f;
    }

    // Driver mood one-hot (dims 19-24)
    int moodIdx = static_cast<int>(fullUco.driverMood);
    if (moodIdx >= 0 && moodIdx < 6) {
        embedding[19 + moodIdx] = 1.0f;
    }

    // Light level one-hot (dims 25-27)
    int lightIdx = static_cast<int>(fullUco.lightLevel);
    if (lightIdx > 0 && lightIdx <= 3) {
        embedding[24 + lightIdx] = 1.0f;
    }

    // Scene type indicators (dims 28-33)
    // Infer scene from context
    if (fullUco.dayOfWeek == DayType::WEEKDAY &&
        (fullUco.timeOfDay == TimeBin::MORNING || fullUco.timeOfDay == TimeBin::EVENING)) {
        embedding[28] = 1.0f; // Commute
    }
    if (fullUco.passengers.size() > 1) {
        embedding[29] = 1.0f; // Family
    }
    if (fullUco.timeOfDay == TimeBin::EVENING || fullUco.timeOfDay == TimeBin::EARLY_MORNING) {
        embedding[30] = 1.0f; // Night drive
    }
    if (fullUco.tripDurationMin > 60) {
        embedding[31] = 1.0f; // Long trip
    }
    if (fullUco.cabinTemperatureCelsius > 35.0f || fullUco.cabinTemperatureCelsius < 5.0f) {
        embedding[32] = 1.0f; // Weather adapt
    }

    // Continuous features normalized to [0,1] (dims 34-39)
    embedding[34] = std::min(1.0f, std::max(0.0f,
        (fullUco.cabinTemperatureCelsius + 40.0f) / 120.0f)); // [-40,80] → [0,1]
    embedding[35] = std::min(1.0f, std::max(0.0f,
        fullUco.cabinHumidityPercent / 100.0f));
    embedding[36] = std::min(1.0f, std::max(0.0f,
        fullUco.speedKmh / 200.0f));
    embedding[37] = std::min(1.0f, std::max(0.0f, fullUco.stressLevel));
    embedding[38] = std::min(1.0f, std::max(0.0f, fullUco.fatigueScore));
    embedding[39] = std::min(1.0f, std::max(0.0f,
        fullUco.batterySocPercent / 100.0f));

    // Text hash features (dims 40-63): bag-of-characters hash
    // Use FNV-1a hash of text segments to fill remaining dimensions
    const std::string& text = fullUco.rawText;
    if (!text.empty()) {
        for (int dim = 40; dim < 64; ++dim) {
            uint64_t hash = 14695981039346656037ULL;
            hash ^= static_cast<uint64_t>(dim);
            hash *= 1099511628211ULL;
            for (char ch : text) {
                hash ^= static_cast<uint64_t>(ch);
                hash *= 1099511628211ULL;
            }
            // Map hash to [-1, 1] range
            embedding[dim] = static_cast<float>(
                static_cast<int64_t>(hash % 2000) - 1000) / 1000.0f;
        }
    }

    // L2 normalize the embedding
    float norm = 0.0f;
    for (float val : embedding) {
        norm += val * val;
    }
    norm = std::sqrt(norm);
    if (norm > 1e-6f) {
        for (float& val : embedding) {
            val /= norm;
        }
    }

    return embedding;
}

} // namespace neuromem
