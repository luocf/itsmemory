#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Unified Context Object - parsed from JSON input
struct UnifiedContextObject {
    std::string schemaVersion = "3.0";
    ContextId contextId;
    Timestamp timestamp;
    TripChainId tripChainId;

    // User
    UserId userId;
    std::vector<std::string> passengers;

    // Intent
    std::string rawText;
    ParsedAction parsedAction = ParsedAction::UNKNOWN;
    Confidence intentConfidence = 0.0f;

    // Environment
    TimeBin timeOfDay = TimeBin::MORNING;
    DayType dayOfWeek = DayType::WEEKDAY;
    std::string geoCluster;
    std::vector<std::string> poiNearby;
    float cabinTemperatureCelsius = 22.0f;
    float cabinHumidityPercent = 50.0f;
    LightLevel lightLevel = LightLevel::BRIGHT;

    // Vehicle state
    float speedKmh = 0.0f;
    float batterySocPercent = 100.0f;
    std::string currentApp;
    bool bluetoothConnected = false;
    int32_t tripDurationMin = 0;

    // Affective state
    DriverMood driverMood = DriverMood::NEUTRAL;
    float stressLevel = 0.0f;
    float fatigueScore = 0.0f;

    // Recent interactions
    std::vector<ActionRecord> recentInteractions;

    // OEM extensions (opaque)
    std::string oemExtensions;

    // ── UCO v3.1 extensions ──────────────────────────────────────

    // Enhanced passenger info with FaceID
    std::vector<PassengerInfo> passengerDetails;

    // Dialog turns from current conversation
    std::vector<DialogTurn> dialogTurns;

    // Entities extracted by upstream NLU
    std::vector<ExtractedEntity> extractedEntities;

    // Visual perception from cabin/exterior cameras
    VisualPerception visualPerception;

    // Time reference parsed by NLU ("上周", "昨天", "刚才")
    std::optional<TimeReference> timeReference;

    // Media detail for MEDIA_CONTROL events
    std::optional<MediaDetail> mediaDetail;

    // POI detail for NAVIGATION events
    std::optional<PoiDetail> poiDetail;

    // Agent memory policy: when false, ProcessContext may retrieve/route
    // but must not persist EMU / graph / conversation / visual LTM.
    // Default true preserves legacy write-on-ProcessContext behavior.
    bool persistMemory = true;
};

// Validation result
struct ValidationResult {
    ErrorCode errorCode = ErrorCode::OK;
    std::vector<std::string> warnings;
    std::vector<std::string> errors;

    bool isValid() const { return errorCode == ErrorCode::OK; }
};

// UCO Validator - validates and parses incoming UCO JSON
class UcoValidator {
public:
    explicit UcoValidator(const Config& config);

    // Parse UCO from JSON string
    ValidationResult parseAndValidate(const std::string& jsonStr, UnifiedContextObject& outUco);

    // Validate an already-parsed UCO
    ValidationResult validate(const UnifiedContextObject& uco);

private:
    ValidationResult validateSchemaVersion(const UnifiedContextObject& uco);
    ValidationResult validateRequiredFields(const UnifiedContextObject& uco);
    ValidationResult validateFieldRanges(const UnifiedContextObject& uco);

    ParsedAction parseActionString(const std::string& actionStr);
    TimeBin parseTimeBin(const std::string& timeBinStr);
    DayType parseDayType(const std::string& dayTypeStr);
    DriverMood parseMood(const std::string& moodStr);
    LightLevel parseLightLevel(const std::string& levelStr);
    void loadRobotActionProfile(const std::string& path);

    [[maybe_unused]] const Config& config_;
    // Robot action id → ParsedAction (from robot_actions.json maps_to)
    std::unordered_map<std::string, ParsedAction> robotActionMap_;
};

} // namespace neuromem
