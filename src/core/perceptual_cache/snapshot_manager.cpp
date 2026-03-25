#include "core/perceptual_cache/snapshot_manager.h"

#include <algorithm>
#include <sstream>

#include "common/logger.h"

namespace neuromem {

SnapshotManager::SnapshotManager(const Config& config) : config_(config) {
    sessionStartTime_ = std::chrono::system_clock::now();
}

void SnapshotManager::addUco(const UnifiedContextObject& uco) {
    std::lock_guard<std::mutex> lock(mutex_);

    // L1: Update latest full UCO
    latestFullUco_ = uco;

    // L2: Add summary
    auto summary = createSummary(uco);
    recentSummaries_.push_back(summary);

    // Trim L2 by capacity
    while (static_cast<int32_t>(recentSummaries_.size()) > config_.perceptualCache.l2Capacity) {
        recentSummaries_.pop_front();
    }

    // Trim L2 by TTL
    auto cutoff = uco.timestamp - std::chrono::seconds(config_.perceptualCache.l2TtlSeconds);
    while (!recentSummaries_.empty() && recentSummaries_.front().timestamp < cutoff) {
        recentSummaries_.pop_front();
    }

    // L3: Update topic summary
    updateTopicSummary(uco);

    sessionUcoCount_++;
    NM_LOG_DEBUG("Snapshot updated: L1=full, L2=%zu summaries, L3=%s",
                 recentSummaries_.size(), topicSummary_.topic.c_str());
}

const UnifiedContextObject* SnapshotManager::getLatestFullUco() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return latestFullUco_.has_value() ? &latestFullUco_.value() : nullptr;
}

std::vector<UcoSummary> SnapshotManager::getRecentSummaries() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::vector<UcoSummary>(recentSummaries_.begin(), recentSummaries_.end());
}

const TopicSummary& SnapshotManager::getTopicSummary() const {
    return topicSummary_;
}

std::string SnapshotManager::getMultiScaleContext() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::ostringstream context;

    // L1: Latest round
    if (latestFullUco_) {
        context << "[Latest] " << parsedActionToString(latestFullUco_->parsedAction)
                << ": " << latestFullUco_->rawText;
    }

    // L2: Recent key events
    context << " | [Recent] ";
    for (const auto& summary : recentSummaries_) {
        context << summary.briefDescription << "; ";
    }

    // L3: Topic
    context << " | [Topic] " << topicSummary_.topic
            << ", " << topicSummary_.predictedIntent;

    return context.str();
}

void SnapshotManager::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    latestFullUco_.reset();
    recentSummaries_.clear();
    topicSummary_ = TopicSummary{};
    sessionUcoCount_ = 0;
    sessionStartTime_ = std::chrono::system_clock::now();
}

int32_t SnapshotManager::getSessionUcoCount() const {
    return sessionUcoCount_;
}

UcoSummary SnapshotManager::createSummary(const UnifiedContextObject& uco) const {
    UcoSummary summary;
    summary.contextId = uco.contextId;
    summary.timestamp = uco.timestamp;
    summary.action = uco.parsedAction;
    summary.rawText = uco.rawText;
    summary.mood = uco.driverMood;
    summary.geoCluster = uco.geoCluster;

    // Check if last interaction was accepted
    if (!uco.recentInteractions.empty()) {
        summary.userAccepted = uco.recentInteractions.back().userAccepted;
    }

    summary.briefDescription = generateBriefDescription(uco);
    return summary;
}

void SnapshotManager::updateTopicSummary(const UnifiedContextObject& uco) {
    if (topicSummary_.eventCount == 0) {
        topicSummary_.startTime = uco.timestamp;
    }
    topicSummary_.endTime = uco.timestamp;
    topicSummary_.eventCount++;

    // Update dominant mood (simple: use latest)
    if (uco.driverMood != DriverMood::UNKNOWN) {
        topicSummary_.dominantMood = uco.driverMood;
    }

    // Trim L3 by TTL (1 hour)
    auto hourAgo = uco.timestamp - std::chrono::seconds(config_.perceptualCache.l3TtlSeconds);
    if (topicSummary_.startTime < hourAgo) {
        topicSummary_.startTime = hourAgo;
    }

    // Infer topic and predict intent
    topicSummary_.topic = inferTopic();
    topicSummary_.predictedIntent = predictIntent();
}

std::string SnapshotManager::generateBriefDescription(const UnifiedContextObject& uco) const {
    std::string desc;

    // Add mood tag if notable
    if (uco.driverMood == DriverMood::FRUSTRATED || uco.driverMood == DriverMood::ANGRY) {
        desc += "[frustrated] ";
    } else if (uco.driverMood == DriverMood::TIRED) {
        desc += "[tired] ";
    }

    // Count repeated actions
    int32_t repeatCount = 0;
    for (const auto& summary : recentSummaries_) {
        if (summary.action == uco.parsedAction) {
            repeatCount++;
        }
    }

    if (repeatCount > 1) {
        desc += "用户" + parsedActionToString(uco.parsedAction) + "了" +
                std::to_string(repeatCount + 1) + "次";
    } else {
        desc += parsedActionToString(uco.parsedAction);
        if (!uco.rawText.empty()) {
            desc += ": " + uco.rawText;
        }
    }

    return desc;
}

std::string SnapshotManager::inferTopic() const {
    if (!latestFullUco_) return "unknown";

    const auto& uco = *latestFullUco_;

    // Infer based on time + location + passengers
    std::string topic;

    if (uco.dayOfWeek == DayType::WEEKDAY) {
        if (uco.timeOfDay == TimeBin::MORNING) {
            topic = "工作日早晨通勤";
        } else if (uco.timeOfDay == TimeBin::EVENING) {
            topic = "工作日傍晚回家";
        } else {
            topic = "工作日出行";
        }
    } else {
        if (uco.passengers.size() > 1) {
            topic = "周末家庭出行";
        } else {
            topic = "周末个人出行";
        }
    }

    if (!uco.geoCluster.empty()) {
        topic += " (" + uco.geoCluster + ")";
    }

    return topic;
}

std::string SnapshotManager::predictIntent() const {
    if (!latestFullUco_) return "";

    const auto& uco = *latestFullUco_;

    // Simple intent prediction based on context
    if (uco.cabinTemperatureCelsius > 28.0f) {
        return "可能需要调低空调";
    }
    if (uco.cabinTemperatureCelsius < 18.0f) {
        return "可能需要调高空调";
    }
    if (uco.driverMood == DriverMood::TIRED) {
        return "可能需要提神音乐或休息提醒";
    }
    if (uco.tripDurationMin > 60) {
        return "长途驾驶，可能需要休息建议";
    }

    return "正常驾驶中";
}

} // namespace neuromem
