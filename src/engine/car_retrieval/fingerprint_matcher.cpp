#include "engine/car_retrieval/fingerprint_matcher.h"

#include <algorithm>
#include <sstream>

#include "common/logger.h"
#include "common/timer.h"

namespace neuromem {

// --- FingerprintSegments implementation ---

Fingerprint FingerprintSegments::toFingerprint() const {
    return actionType + ":" + timeBin + ":" + locationCluster + ":" +
           moodCategory + ":" + temperatureZone + ":" + passengerBand;
}

FingerprintSegments FingerprintSegments::fromFingerprint(const Fingerprint& fp) {
    FingerprintSegments segments;
    std::istringstream stream(fp);
    std::string token;

    if (std::getline(stream, token, ':')) segments.actionType = token;
    if (std::getline(stream, token, ':')) segments.timeBin = token;
    if (std::getline(stream, token, ':')) segments.locationCluster = token;
    if (std::getline(stream, token, ':')) segments.moodCategory = token;
    if (std::getline(stream, token, ':')) segments.temperatureZone = token;
    if (std::getline(stream, token, ':')) segments.passengerBand = token;

    return segments;
}

int32_t FingerprintSegments::countMatchingSegments(const FingerprintSegments& other) const {
    int32_t matchCount = 0;
    if (actionType == other.actionType && !actionType.empty()) matchCount++;
    if (timeBin == other.timeBin && !timeBin.empty()) matchCount++;
    if (locationCluster == other.locationCluster && !locationCluster.empty()) matchCount++;
    if (moodCategory == other.moodCategory && !moodCategory.empty()) matchCount++;
    if (temperatureZone == other.temperatureZone && !temperatureZone.empty()) matchCount++;
    if (passengerBand == other.passengerBand && !passengerBand.empty()) matchCount++;
    return matchCount;
}

// --- FingerprintMatcher implementation ---

FingerprintMatcher::FingerprintMatcher(const Config& config) : config_(config) {}

void FingerprintMatcher::addFingerprint(const Fingerprint& fingerprint,
                                         const EmuId& emuId, Strength strength) {
    IndexEntry entry;
    entry.emuId = emuId;
    entry.strength = strength;
    index_[fingerprint].push_back(entry);
    reverseIndex_[emuId] = fingerprint;
}

void FingerprintMatcher::addFingerprintForUser(const Fingerprint& fingerprint,
                                                const EmuId& emuId,
                                                Strength strength,
                                                const UserId& userId) {
    IndexEntry entry;
    entry.emuId = emuId;
    entry.strength = strength;
    entry.userId = userId;
    index_[fingerprint].push_back(entry);
    reverseIndex_[emuId] = fingerprint;
    userIndex_[userId].push_back(emuId);
}

void FingerprintMatcher::removeFingerprint(const Fingerprint& fingerprint,
                                            const EmuId& emuId) {
    auto it = index_.find(fingerprint);
    if (it != index_.end()) {
        auto& entries = it->second;

        // Remove from user index before erasing
        for (const auto& entry : entries) {
            if (entry.emuId == emuId && !entry.userId.empty()) {
                auto userIt = userIndex_.find(entry.userId);
                if (userIt != userIndex_.end()) {
                    auto& userEmus = userIt->second;
                    userEmus.erase(
                        std::remove(userEmus.begin(), userEmus.end(), emuId),
                        userEmus.end());
                    if (userEmus.empty()) {
                        userIndex_.erase(userIt);
                    }
                }
                break;
            }
        }

        entries.erase(
            std::remove_if(entries.begin(), entries.end(),
                           [&emuId](const IndexEntry& entry) {
                               return entry.emuId == emuId;
                           }),
            entries.end());
        if (entries.empty()) {
            index_.erase(it);
        }
    }
    reverseIndex_.erase(emuId);
}

std::vector<FingerprintMatch> FingerprintMatcher::match(
    const Fingerprint& queryFingerprint, int32_t maxResults) const {

    ScopedTimer timer("FingerprintMatcher::match");
    std::vector<FingerprintMatch> results;

    auto it = index_.find(queryFingerprint);
    if (it == index_.end()) {
        return results;
    }

    const auto& entries = it->second;
    for (const auto& entry : entries) {
        FingerprintMatch matchResult;
        matchResult.emuId = entry.emuId;
        matchResult.fingerprint = queryFingerprint;
        matchResult.score = 1.0f;
        matchResult.engramStrength = entry.strength;
        matchResult.isExactMatch = true;
        matchResult.userId = entry.userId;
        results.push_back(matchResult);
    }

    std::sort(results.begin(), results.end(),
              [](const FingerprintMatch& a, const FingerprintMatch& b) {
                  return a.engramStrength > b.engramStrength;
              });

    if (static_cast<int32_t>(results.size()) > maxResults) {
        results.resize(maxResults);
    }

    NM_LOG_DEBUG("Fingerprint exact match: query=%s, found=%zu",
                 queryFingerprint.c_str(), results.size());

    return results;
}

std::vector<FingerprintMatch> FingerprintMatcher::fuzzyMatch(
    const Fingerprint& queryFingerprint,
    int32_t minMatchSegments,
    int32_t maxResults) const {

    ScopedTimer timer("FingerprintMatcher::fuzzyMatch");
    std::vector<FingerprintMatch> results;

    FingerprintSegments querySegments = FingerprintSegments::fromFingerprint(queryFingerprint);

    for (const auto& [storedFingerprint, entries] : index_) {
        if (storedFingerprint == queryFingerprint) {
            // Exact matches handled separately
            for (const auto& entry : entries) {
                FingerprintMatch matchResult;
                matchResult.emuId = entry.emuId;
                matchResult.fingerprint = storedFingerprint;
                matchResult.score = 1.0f;
                matchResult.engramStrength = entry.strength;
                matchResult.isExactMatch = true;
                matchResult.userId = entry.userId;
                results.push_back(matchResult);
            }
            continue;
        }

        FingerprintSegments storedSegments =
            FingerprintSegments::fromFingerprint(storedFingerprint);
        int32_t matchingCount = querySegments.countMatchingSegments(storedSegments);

        if (matchingCount >= minMatchSegments) {
            float fuzzyScore = static_cast<float>(matchingCount) /
                               static_cast<float>(FingerprintSegments::TOTAL_SEGMENTS);

            for (const auto& entry : entries) {
                FingerprintMatch matchResult;
                matchResult.emuId = entry.emuId;
                matchResult.fingerprint = storedFingerprint;
                matchResult.score = fuzzyScore;
                matchResult.engramStrength = entry.strength;
                matchResult.isExactMatch = false;
                matchResult.userId = entry.userId;
                results.push_back(matchResult);
            }
        }
    }

    // Sort by score * strength descending
    std::sort(results.begin(), results.end(),
              [](const FingerprintMatch& a, const FingerprintMatch& b) {
                  float scoreA = a.score * (0.5f + 0.5f * a.engramStrength);
                  float scoreB = b.score * (0.5f + 0.5f * b.engramStrength);
                  return scoreA > scoreB;
              });

    if (static_cast<int32_t>(results.size()) > maxResults) {
        results.resize(maxResults);
    }

    NM_LOG_DEBUG("Fingerprint fuzzy match: query=%s, minSegments=%d, found=%zu",
                 queryFingerprint.c_str(), minMatchSegments, results.size());

    return results;
}

std::vector<FingerprintMatch> FingerprintMatcher::matchForUser(
    const Fingerprint& queryFingerprint,
    const UserId& userId,
    int32_t maxResults) const {

    ScopedTimer timer("FingerprintMatcher::matchForUser");

    // Get user's EMU set for filtering
    auto userIt = userIndex_.find(userId);
    if (userIt == userIndex_.end()) {
        return {};
    }

    std::unordered_map<EmuId, bool> userEmuSet;
    for (const auto& emuId : userIt->second) {
        userEmuSet[emuId] = true;
    }

    auto allMatches = match(queryFingerprint, maxResults * 2);

    std::vector<FingerprintMatch> filtered;
    for (auto& matchResult : allMatches) {
        if (userEmuSet.count(matchResult.emuId) > 0 ||
            matchResult.userId == userId) {
            filtered.push_back(std::move(matchResult));
            if (static_cast<int32_t>(filtered.size()) >= maxResults) break;
        }
    }

    return filtered;
}

std::vector<FingerprintMatch> FingerprintMatcher::fuzzyMatchForUser(
    const Fingerprint& queryFingerprint,
    const UserId& userId,
    int32_t minMatchSegments,
    int32_t maxResults) const {

    ScopedTimer timer("FingerprintMatcher::fuzzyMatchForUser");

    auto userIt = userIndex_.find(userId);
    if (userIt == userIndex_.end()) {
        return {};
    }

    std::unordered_map<EmuId, bool> userEmuSet;
    for (const auto& emuId : userIt->second) {
        userEmuSet[emuId] = true;
    }

    auto allMatches = fuzzyMatch(queryFingerprint, minMatchSegments, maxResults * 2);

    std::vector<FingerprintMatch> filtered;
    for (auto& matchResult : allMatches) {
        if (userEmuSet.count(matchResult.emuId) > 0 ||
            matchResult.userId == userId) {
            filtered.push_back(std::move(matchResult));
            if (static_cast<int32_t>(filtered.size()) >= maxResults) break;
        }
    }

    return filtered;
}

void FingerprintMatcher::updateStrength(const EmuId& emuId, Strength newStrength) {
    auto revIt = reverseIndex_.find(emuId);
    if (revIt == reverseIndex_.end()) return;

    auto indexIt = index_.find(revIt->second);
    if (indexIt == index_.end()) return;

    for (auto& entry : indexIt->second) {
        if (entry.emuId == emuId) {
            entry.strength = newStrength;
            break;
        }
    }
}

size_t FingerprintMatcher::size() const {
    size_t total = 0;
    for (const auto& [fp, entries] : index_) {
        total += entries.size();
    }
    return total;
}

void FingerprintMatcher::clear() {
    // Swap with empty maps to release bucket arrays.
    // std::unordered_map::clear() keeps the bucket allocation, which
    // prevents RSS from dropping after bulk deletions (PT-STR-004).
    decltype(index_)().swap(index_);
    decltype(reverseIndex_)().swap(reverseIndex_);
    decltype(userIndex_)().swap(userIndex_);
}

void FingerprintMatcher::rebuild(const std::vector<EventMemoryUnit>& emus) {
    clear();
    for (const auto& emu : emus) {
        if (!emu.contextFingerprint.empty() && emu.state != MemoryState::FORGOTTEN) {
            addFingerprintForUser(emu.contextFingerprint, emu.emuId,
                                  emu.engramStrength, emu.userId);
        }
    }
    NM_LOG_INFO("Fingerprint index rebuilt: %zu entries, %zu users",
                size(), userIndex_.size());
}

Fingerprint FingerprintMatcher::generateEnhancedFingerprint(
    ParsedAction actionType,
    const ContextSnapshot& context) {

    FingerprintSegments segments;
    segments.actionType = parsedActionToString(actionType);

    // Time bin segment
    switch (context.timeBin) {
        case TimeBin::EARLY_MORNING: segments.timeBin = "early_morning"; break;
        case TimeBin::MORNING:       segments.timeBin = "morning"; break;
        case TimeBin::AFTERNOON:     segments.timeBin = "afternoon"; break;
        case TimeBin::EVENING:       segments.timeBin = "evening"; break;
        default:                     segments.timeBin = "unknown"; break;
    }

    // Location cluster
    segments.locationCluster = context.locationCluster.empty() ?
        "unknown" : context.locationCluster;

    // Mood category
    segments.moodCategory = classifyMoodCategory(context.driverMood);

    // Temperature zone
    segments.temperatureZone = classifyTemperatureZone(context.cabinTemperatureCelsius);

    // Passenger band
    segments.passengerBand = classifyPassengerBand(context.passengerCount);

    return segments.toFingerprint();
}

std::string FingerprintMatcher::classifyTemperatureZone(float temperatureCelsius) {
    if (temperatureCelsius < 10.0f) return "cold";
    if (temperatureCelsius < 22.0f) return "mild";
    if (temperatureCelsius < 30.0f) return "warm";
    return "hot";
}

std::string FingerprintMatcher::classifyPassengerBand(int32_t passengerCount) {
    if (passengerCount <= 1) return "solo";
    if (passengerCount == 2) return "pair";
    if (passengerCount <= 4) return "group";
    return "crowd";
}

std::string FingerprintMatcher::classifyMoodCategory(DriverMood mood) {
    switch (mood) {
        case DriverMood::HAPPY:
            return "positive";
        case DriverMood::NEUTRAL:
            return "neutral";
        case DriverMood::FRUSTRATED:
        case DriverMood::ANGRY:
            return "negative";
        case DriverMood::ANXIOUS:
        case DriverMood::TIRED:
            return "stressed";
        case DriverMood::UNKNOWN:
        default:
            return "neutral";
    }
}

} // namespace neuromem
