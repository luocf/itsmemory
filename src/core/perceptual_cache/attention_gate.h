#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "core/perceptual_cache/uco_validator.h"

namespace neuromem {

// Filtered UCO - only contains task-relevant fields
struct FilteredUco {
    ContextId contextId;
    Timestamp timestamp;
    TripChainId tripChainId;
    UserId userId;
    ParsedAction parsedAction = ParsedAction::UNKNOWN;
    std::string rawText;
    Confidence intentConfidence = 0.0f;

    // Only populated if relevant to current task
    std::optional<float> cabinTemperatureCelsius;  // legacy; unused in robot defaults
    std::optional<float> cabinHumidityPercent;
    std::optional<LightLevel> lightLevel;
    std::optional<std::string> geoCluster;         // stores place_id
    std::optional<TimeBin> timeOfDay;
    std::optional<DayType> dayOfWeek;
    std::optional<DriverMood> driverMood;
    std::optional<float> stressLevel;
    std::optional<float> speedKmh;
    std::optional<float> batterySocPercent;        // robot: battery_pct
    std::optional<int32_t> passengerCount;         // robot: human_count
    std::optional<std::string> currentApp;
    std::optional<bool> bluetoothConnected;
    std::optional<int32_t> tripDurationMin;

    std::vector<ActionRecord> recentInteractions;
};

// Attention Gate - filters UCO fields based on current task
class AttentionGate {
public:
    explicit AttentionGate(const Config& config);

    // Filter UCO based on parsed action (task type)
    FilteredUco filter(const UnifiedContextObject& uco);

    // Get relevant field names for a task type
    std::vector<std::string> getRelevantFields(ParsedAction action) const;

    // Overlay fields from JSON profile (robot / cockpit domain). Returns true if loaded.
    bool loadFieldMapOverlay(const std::string& jsonPath);

    // True when an external overlay was applied
    bool hasExternalOverlay() const { return overlayLoaded_; }

private:
    using FieldSet = std::unordered_set<std::string>;

    void initializeFieldMaps();
    static ParsedAction parseActionName(const std::string& name);
    static bool fieldRelevant(const FieldSet& fields, const char* robotKey,
                              const char* legacyKey);

    [[maybe_unused]] const Config& config_;
    bool overlayLoaded_ = false;

    std::unordered_map<ParsedAction, FieldSet> taskFieldMap_;
};

} // namespace neuromem
