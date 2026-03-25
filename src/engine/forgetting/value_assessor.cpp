#include "engine/forgetting/value_assessor.h"

#include <algorithm>
#include <cmath>

#include "common/logger.h"

namespace neuromem {

ValueAssessor::ValueAssessor(const Config& config) : config_(config) {}

ValueAssessment ValueAssessor::assessEmu(const EventMemoryUnit& emu) const {
    ValueAssessment assessment;
    assessment.memoryId = emu.emuId;
    assessment.sourceType = MemorySourceType::EMU;

    float recencyScore = computeRecencyScore(emu.lastAccessTime);
    float frequencyScore = computeFrequencyScore(emu.accessCount);
    float importanceScore = computeUserImportanceScore(emu);
    float strengthScore = emu.engramStrength;

    // Weighted combination
    assessment.valueScore = 0.25f * recencyScore +
                            0.25f * frequencyScore +
                            0.25f * importanceScore +
                            0.25f * strengthScore;

    assessment.isHighValue = assessment.valueScore > 0.7f;
    assessment.shouldProtect = shouldProtect(emu);

    if (assessment.shouldProtect) {
        assessment.reason = "Protected: high-value memory";
    } else if (assessment.valueScore < 0.2f) {
        assessment.reason = "Low value: candidate for cleanup";
    } else {
        assessment.reason = "Normal value";
    }

    return assessment;
}

ValueAssessment ValueAssessor::assessSmk(const SceneMemory& smk) const {
    ValueAssessment assessment;
    assessment.memoryId = smk.smkId;
    assessment.sourceType = MemorySourceType::SMK;

    // SMK value based on trigger count, success rate, and strength
    float triggerScore = std::min(1.0f,
        static_cast<float>(smk.triggerCount) / 20.0f);
    float successScore = smk.successRate;
    float strengthScore = smk.engramStrength;

    assessment.valueScore = 0.3f * triggerScore +
                            0.4f * successScore +
                            0.3f * strengthScore;

    assessment.isHighValue = assessment.valueScore > 0.7f;
    assessment.shouldProtect = (smk.successRate >= config_.skillPromotion.minSuccessRate);

    if (assessment.shouldProtect) {
        assessment.reason = "Protected: high success rate SMK";
    } else if (assessment.valueScore < 0.2f) {
        assessment.reason = "Low value SMK: candidate for cleanup";
    } else {
        assessment.reason = "Normal value SMK";
    }

    return assessment;
}

std::vector<ValueAssessment> ValueAssessor::rankForCleanup(
    const std::vector<EventMemoryUnit>& emus) const {

    std::vector<ValueAssessment> assessments;
    assessments.reserve(emus.size());

    for (const auto& emu : emus) {
        assessments.push_back(assessEmu(emu));
    }

    // Sort ascending by value (lowest value first = cleanup priority)
    std::sort(assessments.begin(), assessments.end(),
              [](const ValueAssessment& a, const ValueAssessment& b) {
                  return a.valueScore < b.valueScore;
              });

    return assessments;
}

bool ValueAssessor::shouldProtect(const EventMemoryUnit& emu) const {
    // Protect skill-promoted memories
    if (emu.state == MemoryState::SKILL_PROMOTED) return true;

    // Protect reinforced memories with high strength
    if (emu.state == MemoryState::REINFORCED && emu.engramStrength > 0.8f) return true;

    // Protect frequently accessed memories
    if (emu.accessCount > 10) return true;

    // Protect user-initiated actions with high acceptance
    if (emu.action.userInitiated && emu.action.userAccepted &&
        emu.engramStrength > 0.6f) return true;

    return false;
}

bool ValueAssessor::isExpired(const EventMemoryUnit& emu) const {
    auto now = std::chrono::system_clock::now();
    auto daysSinceAccess = std::chrono::duration_cast<std::chrono::hours>(
        now - emu.lastAccessTime).count() / 24;

    // Determine TTL based on access frequency
    int32_t ttlDays;
    if (emu.accessCount <= 2) {
        ttlDays = config_.forgetting.emuLowFreqTtlDays;  // 7 days
    } else if (emu.accessCount <= 5) {
        ttlDays = config_.forgetting.emuMidFreqTtlDays;  // 30 days
    } else {
        ttlDays = config_.forgetting.emuMidFreqTtlDays * 3; // 90 days for high-freq
    }

    return daysSinceAccess > ttlDays;
}

bool ValueAssessor::isExpired(const SceneMemory& smk) const {
    auto now = std::chrono::system_clock::now();
    auto daysSinceUpdate = std::chrono::duration_cast<std::chrono::hours>(
        now - smk.lastUpdatedTime).count() / 24;

    return daysSinceUpdate > config_.forgetting.smkLowFreqTtlDays; // 90 days
}

float ValueAssessor::computeRecencyScore(Timestamp lastAccess) const {
    auto now = std::chrono::system_clock::now();
    auto hoursSinceAccess = std::chrono::duration_cast<std::chrono::hours>(
        now - lastAccess).count();

    // Exponential decay: score = exp(-0.005 * hours)
    return std::exp(-0.005f * static_cast<float>(hoursSinceAccess));
}

float ValueAssessor::computeFrequencyScore(int32_t accessCount) const {
    // Log-scaled frequency: score = log2(count+1) / 5
    return std::min(1.0f, std::log2(static_cast<float>(accessCount + 1)) / 5.0f);
}

float ValueAssessor::computeUserImportanceScore(const EventMemoryUnit& emu) const {
    float score = 0.0f;

    // User-initiated actions are more important
    if (emu.action.userInitiated) score += 0.3f;

    // Accepted actions are more important
    if (emu.action.userAccepted) score += 0.3f;

    // Emotional context increases importance
    if (emu.contextSnapshot.driverMood == DriverMood::FRUSTRATED ||
        emu.contextSnapshot.driverMood == DriverMood::ANGRY) {
        score += 0.2f;
    }

    // High stress context increases importance
    if (emu.contextSnapshot.stressLevel > 0.7f) {
        score += 0.2f;
    }

    return std::min(1.0f, score);
}

} // namespace neuromem
