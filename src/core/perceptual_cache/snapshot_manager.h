#pragma once

#include <deque>
#include <mutex>
#include <string>

#include "common/config.h"
#include "common/types.h"
#include "core/perceptual_cache/uco_validator.h"

namespace neuromem {

// UCO Summary for L2/L3 cache
struct UcoSummary {
    ContextId contextId;
    Timestamp timestamp;
    ParsedAction action = ParsedAction::UNKNOWN;
    std::string rawText;
    DriverMood mood = DriverMood::NEUTRAL;
    std::string geoCluster;
    bool userAccepted = false;
    std::string briefDescription; // e.g., "[frustrated] 用户调了3次空调"
};

// Topic summary for L3 cache
struct TopicSummary {
    Timestamp startTime;
    Timestamp endTime;
    std::string topic;           // e.g., "通勤回家中"
    std::string predictedIntent; // e.g., "可能需要调空调"
    int32_t eventCount = 0;
    DriverMood dominantMood = DriverMood::NEUTRAL;
};

// Snapshot Manager - manages multi-scale UCO cache
// L1: Latest 1 full UCO (current session)
// L2: Latest 3 UCO summaries (10 minutes)
// L3: Latest 1-hour topic summary
class SnapshotManager {
public:
    explicit SnapshotManager(const Config& config);

    // Add a new UCO to the cache
    void addUco(const UnifiedContextObject& uco);

    // Get L1: latest full UCO
    const UnifiedContextObject* getLatestFullUco() const;

    // Get L2: recent summaries
    std::vector<UcoSummary> getRecentSummaries() const;

    // Get L3: topic summary
    const TopicSummary& getTopicSummary() const;

    // Get multi-scale context string for working memory
    std::string getMultiScaleContext() const;

    // Reset on trip start
    void reset();

    // Get count of UCOs processed in current session
    int32_t getSessionUcoCount() const;

private:
    UcoSummary createSummary(const UnifiedContextObject& uco) const;
    void updateTopicSummary(const UnifiedContextObject& uco);
    std::string generateBriefDescription(const UnifiedContextObject& uco) const;
    std::string inferTopic() const;
    std::string predictIntent() const;

    const Config& config_;
    mutable std::mutex mutex_;

    // L1: Latest full UCO
    std::optional<UnifiedContextObject> latestFullUco_;

    // L2: Recent summaries (up to l2Capacity, within l2TtlSeconds)
    std::deque<UcoSummary> recentSummaries_;

    // L3: Topic summary
    TopicSummary topicSummary_;

    // Session tracking
    int32_t sessionUcoCount_ = 0;
    Timestamp sessionStartTime_;
};

} // namespace neuromem
