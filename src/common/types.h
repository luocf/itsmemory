#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace neuromem {

// Time types
using Timestamp = std::chrono::system_clock::time_point;
using Duration = std::chrono::milliseconds;
using SteadyClock = std::chrono::steady_clock;
using SteadyTimestamp = std::chrono::steady_clock::time_point;

// ID types
using ContextId = std::string;
using EmuId = std::string;
using SmkId = std::string;
using SkillId = std::string;
using UserId = std::string;
using UserIdHash = std::string;
using TripChainId = std::string;
// Robot-first public name is SessionId. trip_chain_id is soft-deprecated
// (storage dual-write window); public robot-0.1 RCO must use session_id only.
using SessionId = TripChainId;
using Fingerprint = std::string;

// Strength type [0.0, 1.0]
using Strength = float;

// Confidence type [0.0, 1.0]
using Confidence = float;

// Token count
using TokenCount = uint32_t;

// Parsed action types (12 P0/P1/P2 categories)
enum class ParsedAction : int32_t {
    UNKNOWN = 0,
    CLIMATE_ADJUST = 1,
    MEDIA_CONTROL = 2,
    NAVIGATION = 3,
    SEAT_ADJUST = 4,
    LIGHTING_ADJUST = 5,
    WINDOW_CONTROL = 6,
    BLUETOOTH_EVENT = 7,
    CHILD_CARE = 8,
    VOICE_COMMAND = 9,
    SYSTEM_ALERT = 10,
    ITEM_PLACEMENT = 11,
    TRIP_PLANNING = 12,
};

// Time bin for context fingerprint
enum class TimeBin : int32_t {
    EARLY_MORNING = 0,  // 00:00-06:00
    MORNING = 1,        // 06:00-12:00
    AFTERNOON = 2,      // 12:00-18:00
    EVENING = 3,        // 18:00-24:00
};

// Day type
enum class DayType : int32_t {
    WEEKDAY = 0,
    WEEKEND = 1,
    HOLIDAY = 2,
};

// Memory state (8-state machine)
enum class MemoryState : int32_t {
    EMU_CREATED = 0,
    CONSOLIDATING = 1,
    SMK_FORMED = 2,
    ACTIVE = 3,
    REINFORCED = 4,
    SKILL_PROMOTED = 5,
    DECAYING = 6,
    FORGOTTEN = 7,
};

// Scene type
enum class SceneType : int32_t {
    UNKNOWN = 0,
    COMMUTE = 1,
    FAMILY_OUTING = 2,
    CHILD_PICKUP = 3,
    NIGHT_DRIVE = 4,
    LONG_TRIP = 5,
    WEATHER_ADAPT = 6,
};

// Task type for retrieval
enum class TaskType : int32_t {
    PARTICIPATORY_DIALOG = 0,
    VISUAL_RECALL = 1,
    DOMAIN_ARBITRATION = 2,
    PROACTIVE_SERVICE = 3,
    CROSS_SESSION_CONTINUATION = 4,
    ANOMALY_RECOVERY = 5,
};

// Driver mood
enum class DriverMood : int32_t {
    UNKNOWN = 0,
    NEUTRAL = 1,
    HAPPY = 2,
    FRUSTRATED = 3,
    ANGRY = 4,
    ANXIOUS = 5,
    TIRED = 6,
};

// Light level
enum class LightLevel : int32_t {
    UNKNOWN = 0,
    DARK = 1,
    DIM = 2,
    BRIGHT = 3,
};

// Feedback type
enum class FeedbackType : int32_t {
    ACCEPTED = 0,
    REJECTED = 1,
    MODIFIED = 2,
    IGNORED = 3,
};

// Memory source type for trust weighting
enum class MemorySourceType : int32_t {
    EMU = 0,
    SMK = 1,
    SKILL_PROTOTYPE = 2,
    SEMANTIC = 3,
};

// Retrieval channel
enum class RetrievalChannel : int32_t {
    FINGERPRINT = 0,
    KEYWORD_FTS5 = 1,
    VECTOR_FAISS = 2,
    GRAPH_BOOST = 3,
};

inline std::string retrievalChannelToString(RetrievalChannel channel) {
    switch (channel) {
        case RetrievalChannel::KEYWORD_FTS5: return "KEYWORD_FTS5";
        case RetrievalChannel::VECTOR_FAISS: return "VECTOR_FAISS";
        case RetrievalChannel::GRAPH_BOOST: return "GRAPH_BOOST";
        case RetrievalChannel::FINGERPRINT:
        default: return "FINGERPRINT";
    }
}

// Action value (polymorphic)
using ActionValue = std::variant<int32_t, float, std::string, bool>;

// Context snapshot (lightweight UCO subset for EMU storage)
struct ContextSnapshot {
    std::string locationCluster;
    TimeBin timeBin = TimeBin::MORNING;
    float cabinTemperatureCelsius = 0.0f;
    int32_t passengerCount = 1;
    DriverMood driverMood = DriverMood::NEUTRAL;
    float stressLevel = 0.0f;
    LightLevel lightLevel = LightLevel::UNKNOWN;
};

// Action record
struct ActionRecord {
    std::string actionType;
    ActionValue value;
    bool userInitiated = false;
    bool userAccepted = false;
    Timestamp timestamp;
};

// Retrieval result item
struct RetrievalResultItem {
    std::string memoryId;
    MemorySourceType sourceType = MemorySourceType::EMU;
    float score = 0.0f;
    Strength engramStrength = 0.0f;
    std::string snippet;
    std::string sourceReference;
    Confidence confidence = 0.0f;
    std::string explanation;
    RetrievalChannel primaryChannel = RetrievalChannel::FINGERPRINT;
    float graphScore = 0.0f;
};

// Evidence chain entry
struct EvidenceEntry {
    std::string sourceId;
    MemorySourceType sourceType = MemorySourceType::EMU;
    int32_t supportCount = 0;
    float trustScore = 0.0f;
};

// Suggested action output
struct SuggestedAction {
    std::string actionType;
    ActionValue value;
    Confidence confidence = 0.0f;
    std::string explanation;
    std::string sourceReference;
    std::vector<EvidenceEntry> evidenceChain;
    Duration retrievalLatency{0};
    TokenCount contextTokensUsed = 0;
};

// System status
struct SystemStatus {
    bool healthy = true;
    // Production readiness: healthy && (non-robot or platform adapter bound).
    bool ready = false;
    int64_t ramUsageBytes = 0;
    int64_t ramLimitBytes = 95 * 1024 * 1024; // 95MB
    float cpuUsagePercent = 0.0f;
    int64_t totalEmuCount = 0;
    int64_t totalSmkCount = 0;
    int64_t totalSkillCount = 0;
    bool indexHealthy = true;
    bool encryptionHealthy = true;
    Timestamp lastHeartbeat;

    // Entity Graph Layer (P0)
    bool graphEnabled = false;
    int64_t graphEntityCount = 0;
    int64_t graphEdgeCount = 0;
    int64_t graphMentionCount = 0;

    // Deployment identity
    std::string domain;
    bool platformAdapterBound = false;
    std::string buildVersion;
};

// Diagnostic entry
struct DiagnosticEntry {
    int32_t dtcCode = 0;
    int32_t severity = 0;
    std::string message;
    Timestamp timestamp;
    bool resolved = false;
};

// Helper: convert ParsedAction to string
inline std::string parsedActionToString(ParsedAction action) {
    static const std::unordered_map<ParsedAction, std::string> actionNames = {
        {ParsedAction::UNKNOWN, "UNKNOWN"},
        {ParsedAction::CLIMATE_ADJUST, "CLIMATE_ADJUST"},
        {ParsedAction::MEDIA_CONTROL, "MEDIA_CONTROL"},
        {ParsedAction::NAVIGATION, "NAVIGATION"},
        {ParsedAction::SEAT_ADJUST, "SEAT_ADJUST"},
        {ParsedAction::LIGHTING_ADJUST, "LIGHTING_ADJUST"},
        {ParsedAction::WINDOW_CONTROL, "WINDOW_CONTROL"},
        {ParsedAction::BLUETOOTH_EVENT, "BLUETOOTH_EVENT"},
        {ParsedAction::CHILD_CARE, "CHILD_CARE"},
        {ParsedAction::VOICE_COMMAND, "VOICE_COMMAND"},
        {ParsedAction::SYSTEM_ALERT, "SYSTEM_ALERT"},
        {ParsedAction::ITEM_PLACEMENT, "ITEM_PLACEMENT"},
        {ParsedAction::TRIP_PLANNING, "TRIP_PLANNING"},
    };
    auto iterator = actionNames.find(action);
    return (iterator != actionNames.end()) ? iterator->second : "UNKNOWN";
}

// Helper: convert MemoryState to string
inline std::string memoryStateToString(MemoryState state) {
    static const std::unordered_map<MemoryState, std::string> stateNames = {
        {MemoryState::EMU_CREATED, "EMU_CREATED"},
        {MemoryState::CONSOLIDATING, "CONSOLIDATING"},
        {MemoryState::SMK_FORMED, "SMK_FORMED"},
        {MemoryState::ACTIVE, "ACTIVE"},
        {MemoryState::REINFORCED, "REINFORCED"},
        {MemoryState::SKILL_PROMOTED, "SKILL_PROMOTED"},
        {MemoryState::DECAYING, "DECAYING"},
        {MemoryState::FORGOTTEN, "FORGOTTEN"},
    };
    auto iterator = stateNames.find(state);
    return (iterator != stateNames.end()) ? iterator->second : "UNKNOWN";
}

// Helper: clamp strength to [0.0, 1.0]
inline Strength clampStrength(Strength value) {
    if (value < 0.0f) return 0.0f;
    if (value > 1.0f) return 1.0f;
    return value;
}

// ============================================================
// User Profile data model (doc 06)
// ============================================================

// Passenger role in relationship graph
enum class PassengerRole : int32_t {
    UNKNOWN = 0,
    CHILD = 1,
    SPOUSE = 2,
    PARENT = 3,
    COLLEAGUE = 4,
    FRIEND = 5,
    FAMILY = 6,
};

inline std::string passengerRoleToString(PassengerRole role) {
    static const std::unordered_map<PassengerRole, std::string> names = {
        {PassengerRole::UNKNOWN, "UNKNOWN"},
        {PassengerRole::CHILD, "CHILD"},
        {PassengerRole::SPOUSE, "SPOUSE"},
        {PassengerRole::PARENT, "PARENT"},
        {PassengerRole::COLLEAGUE, "COLLEAGUE"},
        {PassengerRole::FRIEND, "FRIEND"},
        {PassengerRole::FAMILY, "FAMILY"},
    };
    auto it = names.find(role);
    return (it != names.end()) ? it->second : "UNKNOWN";
}

inline PassengerRole passengerRoleFromString(const std::string& roleStr) {
    static const std::unordered_map<std::string, PassengerRole> names = {
        {"UNKNOWN", PassengerRole::UNKNOWN},
        {"CHILD", PassengerRole::CHILD},
        {"SPOUSE", PassengerRole::SPOUSE},
        {"PARENT", PassengerRole::PARENT},
        {"COLLEAGUE", PassengerRole::COLLEAGUE},
        {"FRIEND", PassengerRole::FRIEND},
        {"FAMILY", PassengerRole::FAMILY},
    };
    auto it = names.find(roleStr);
    return (it != names.end()) ? it->second : PassengerRole::UNKNOWN;
}

// Contextual preference: a preference conditioned on time/scene/passenger
struct ContextualPreference {
    TimeBin timeBin = TimeBin::MORNING;
    DayType dayType = DayType::WEEKDAY;
    SceneType sceneType = SceneType::UNKNOWN;
    std::string passengerPattern;       // "solo" / "with_child" / "family"
    ActionValue preferredValue;
    int32_t observationCount = 0;
    Confidence confidence = 0.0f;
};

// Preference snapshot for history tracking (P2 timeline)
struct PreferenceSnapshot {
    ParsedAction actionType = ParsedAction::UNKNOWN;
    ActionValue value;
    Confidence confidence = 0.0f;
    Timestamp timestamp;
    std::string reason;                  // "smk_consolidation" / "user_feedback" / "superseded"
};

// Preference entry for a single action type
struct PreferenceEntry {
    ParsedAction actionType = ParsedAction::UNKNOWN;
    ActionValue preferredValue;         // global default preference (active value)
    Confidence confidence = 0.5f;
    int32_t observationCount = 0;
    Timestamp lastUpdated;
    Timestamp validSince;               // P2: active version start
    std::optional<Timestamp> validUntil; // P2: set when superseded; nullopt = active
    std::vector<EmuId> sourceEmuIds;    // EMUs that established the active value
    std::vector<PreferenceSnapshot> versionHistory; // superseded versions
    std::vector<ContextualPreference> contextConditions;
};

// Relationship entry in the passenger graph
struct RelationshipEntry {
    std::string passengerIdHash;
    PassengerRole role = PassengerRole::UNKNOWN;
    int32_t coTripCount = 0;
    Timestamp firstSeen;
    Timestamp lastSeen;
    std::unordered_map<std::string, ActionValue> preferredActions;

    // v3.1 extensions: FaceID binding + dialog-extracted identity
    std::string faceId;                 // visual FaceID from perception module
    std::string displayName;            // extracted from dialog (e.g. "老婆", "小明")
    Confidence roleConfidence = 0.0f;   // confidence of role inference
    std::string roleSource;             // "rule_inferred" / "dialog_extracted" / "user_confirmed"
    std::vector<std::string> mentionedInDialogs; // conversation IDs referencing this person
};

// Habit pattern: time × scene × action behavioral pattern
struct HabitPattern {
    TimeBin timeBin = TimeBin::MORNING;
    DayType dayType = DayType::WEEKDAY;
    SceneType sceneType = SceneType::UNKNOWN;
    ParsedAction actionType = ParsedAction::UNKNOWN;
    ActionValue preferredValue;
    int32_t frequency = 0;
    float successRate = 0.0f;
    Strength strength = 0.5f;
    Timestamp lastTriggered;
};

// Privacy settings for a user profile
struct ProfilePrivacySettings {
    bool consentGiven = false;
    Timestamp consentTimestamp;
    int32_t retentionDays = -1;         // -1 = permanent
    int32_t anonymizationLevel = 0;     // 0=none, 1=partial, 2=full
};

// Personal Info (v3.1 — identity attributes extracted from dialog)
// Forward-declared here so UserProfile can reference it
struct PersonalInfo {
    std::string displayName;            // "张三" (from dialog extraction)
    std::string ageRange;               // "30-40"
    std::string occupation;             // "工程师"
    std::vector<std::string> hobbies;   // ["钓鱼", "摄影"]
    std::string extractionSource;       // conversation ID that provided this info
    Confidence confidence = 0.0f;
    Timestamp lastUpdated;
};

// Complete user profile
struct UserProfile {
    std::string profileId;              // "profile_{user_id_hash}"
    UserIdHash userIdHash;
    int32_t version = 1;
    Timestamp createdAt;
    Timestamp updatedAt;

    // Preferences: one entry per ParsedAction
    std::unordered_map<ParsedAction, PreferenceEntry> preferences;

    // Relationship graph
    std::vector<RelationshipEntry> relationships;
    std::string primaryDriverPattern = "unknown"; // "solo"/"family"/"commute"

    // Habit matrix
    std::vector<HabitPattern> habits;
    std::vector<SceneType> dominantScenes; // Top-3 by frequency

    // Privacy
    ProfilePrivacySettings privacy;

    // v3.1: Personal identity info extracted from dialog
    std::optional<PersonalInfo> personalInfo;
};

// User preference context returned to CAR engine for personalized ranking
struct UserPreferenceContext {
    std::unordered_map<ParsedAction, ActionValue> preferredActions;
    std::unordered_map<ParsedAction, float> preferenceConfidence;
    SceneType dominantScene = SceneType::UNKNOWN;
    std::string passengerContext;        // "solo" / "with_child" / "family"
    float habitMatchScore = 0.0f;
};

// Profile summary for gRPC GetMemorySummary
struct ProfileSummary {
    int32_t preferenceCount = 0;
    int32_t relationshipCount = 0;
    int32_t habitCount = 0;
    std::string primaryDriverPattern;
    std::vector<std::string> topPreferences; // human-readable summaries
};

// ============================================================
// Conversation Memory (v3.1 — dialog history and summaries)
// ============================================================

// A single dialog turn (user or AI)
struct DialogTurn {
    std::string role;                   // "user" / "assistant" / "system"
    std::string text;                   // utterance content
    Timestamp timestamp;
    std::string speakerFaceId;          // optional: FaceID of the speaker
    std::string speakerName;            // optional: resolved name from relationship graph
};

// Extracted entity from dialog (NER results)
struct ExtractedEntity {
    std::string entityType;             // "PERSON" / "LOCATION" / "SONG" / "MOVIE" / "FOOD" / "POI" / "RELATIONSHIP"
    std::string entityValue;            // "周杰伦" / "西湖" / "晴天"
    std::string entityContext;          // surrounding text for disambiguation
    Confidence confidence = 0.0f;
    std::string relatedPersonFaceId;    // if entity is about a person, link to FaceID
};

// Conversation memory unit — persisted dialog record
struct ConversationMemory {
    std::string conversationId;
    TripChainId tripChainId;
    UserId userId;
    Timestamp startTime;
    Timestamp endTime;

    std::vector<DialogTurn> turns;
    std::string summary;                // LLM-generated conversation summary
    std::vector<ExtractedEntity> extractedEntities;

    Strength engramStrength = 0.7f;
    MemoryState state = MemoryState::EMU_CREATED;
    int32_t accessCount = 0;
    Timestamp lastAccessTime;
};

// ============================================================
// Visual Memory (v3.1 — scene/exterior visual perception records)
// ============================================================

// Visual event type classification
enum class VisualEventType : int32_t {
    UNKNOWN = 0,
    OBJECT_PLACEMENT = 1,              // item placed in scene / room
    CABIN_ACTIVITY = 2,                // legacy alias (cockpit)
    SCENE_ACTIVITY = CABIN_ACTIVITY,   // robot-preferred name for in-scene activity
    TRAFFIC_EVENT = 3,                 // red light, speed camera (legacy exterior)
    PARKING_EVENT = 4,                 // parking spot (legacy exterior)
    PASSENGER_ENTRY_EXIT = 5,          // person enter/leave (legacy / home door)
};

inline std::string visualEventTypeToString(VisualEventType type) {
    switch (type) {
        case VisualEventType::OBJECT_PLACEMENT: return "OBJECT_PLACEMENT";
        case VisualEventType::SCENE_ACTIVITY: return "SCENE_ACTIVITY"; // also CABIN_ACTIVITY
        case VisualEventType::TRAFFIC_EVENT: return "TRAFFIC_EVENT";
        case VisualEventType::PARKING_EVENT: return "PARKING_EVENT";
        case VisualEventType::PASSENGER_ENTRY_EXIT: return "PASSENGER_ENTRY_EXIT";
        default: return "UNKNOWN";
    }
}

// Geo point for exterior events
struct GeoPoint {
    double latitude = 0.0;
    double longitude = 0.0;
};

// Object info — for OBJECT_PLACEMENT events
struct VisualObjectInfo {
    std::string objectType;             // "sunglasses" / "wallet" / "phone" / "umbrella"
    std::string displayName;            // "墨镜" / "钱包"
    std::string locationInCabin;        // scene place (robot: room/surface; legacy cabin slot)
    std::string ownerFaceId;            // FaceID of the person who placed it
    std::string ownerName;              // resolved name from relationship graph
    Confidence detectionConfidence = 0.0f;
};

// Activity info — for CABIN_ACTIVITY events
struct VisualActivityInfo {
    std::string activityType;           // "CHILD_PHONE_USE" / "EATING" / "SLEEPING" / "CRYING"
    std::string personFaceId;
    std::string personName;             // resolved from relationship graph
    float durationMinutes = 0.0f;
    std::string description;            // "宝宝玩手机15分钟"
    Confidence detectionConfidence = 0.0f;
};

// Traffic info — for TRAFFIC_EVENT events
struct VisualTrafficInfo {
    std::string eventType;              // "TRAFFIC_LIGHT" / "SPEED_CAMERA" / "ACCIDENT"
    std::string status;                 // "red" / "green" / "yellow"
    GeoPoint locationGeo;
    std::string locationName;           // "文三路/学院路路口"
    std::string vehicleAction;          // "stopped" / "passed"
    Confidence detectionConfidence = 0.0f;
};

// Parking info — for PARKING_EVENT events
struct VisualParkingInfo {
    std::string spotId;                 // "B2-037"
    GeoPoint locationGeo;
    std::string locationName;           // "银泰城地下停车场"
    bool parkingLineValid = true;       // whether parking line allows parking
    std::string parkingType;            // "underground" / "surface" / "roadside"
    Confidence detectionConfidence = 0.0f;
};

// Visual Memory Unit — a single visual perception record
struct VisualMemoryUnit {
    std::string vmuId;
    Timestamp timestamp;
    TripChainId tripChainId;
    UserId userId;
    VisualEventType visualType = VisualEventType::UNKNOWN;

    // Exactly one of these is populated based on visualType
    std::optional<VisualObjectInfo> objectInfo;
    std::optional<VisualActivityInfo> activityInfo;
    std::optional<VisualTrafficInfo> trafficInfo;
    std::optional<VisualParkingInfo> parkingInfo;

    Strength engramStrength = 0.6f;
    MemoryState state = MemoryState::EMU_CREATED;
    ContextSnapshot contextSnapshot;
    int32_t accessCount = 0;
    Timestamp lastAccessTime;
    Timestamp createdTime;
};

// ============================================================
// UCO v3.1 extensions — visual perception + dialog input
// ============================================================

// Passenger info with optional FaceID (UCO v3.1)
struct PassengerInfo {
    std::string passengerId;
    std::string faceId;                 // from visual perception module
    std::string displayName;            // optional: known name
};

// Scene/cabin object detected by visual perception (robot uses scene semantics)
struct CabinObjectDetection {
    std::string objectType;
    std::string displayName;
    std::string locationInCabin;  // also scene location / place_id text
    Timestamp detectedAt;
    Confidence confidence = 0.0f;
    std::string associatedPersonFaceId;
};
// Robot-preferred alias (storage/struct name remains CabinObjectDetection).
using SceneObjectDetection = CabinObjectDetection;

// Cabin activity detected by visual perception
struct CabinActivityDetection {
    std::string activityType;           // "CHILD_PHONE_USE" / "EATING" / "SLEEPING"
    std::string personFaceId;
    Timestamp startTime;
    float durationMinutes = 0.0f;
    Confidence confidence = 0.0f;
};

// Exterior event detected by visual perception
struct ExteriorEventDetection {
    std::string eventType;              // "TRAFFIC_LIGHT" / "PARKING" / "SPEED_CAMERA"
    std::string status;                 // event-specific status
    GeoPoint locationGeo;
    std::string locationName;
    Timestamp timestamp;
    std::string vehicleAction;          // "stopped" / "passed"
    std::string parkingSpot;            // for PARKING events
    bool parkingLineValid = true;       // for PARKING events
    Confidence confidence = 0.0f;
};

// Visual perception block in UCO v3.1
struct VisualPerception {
    std::vector<CabinObjectDetection> cabinObjects;
    std::vector<CabinActivityDetection> cabinActivities;
    std::vector<ExteriorEventDetection> exteriorEvents;
};

// Media detail for MEDIA_CONTROL events (v3.1 enhancement)
struct MediaDetail {
    std::string songName;
    std::string artist;
    std::string album;
    std::string playlistId;
    std::string playlistName;
    int32_t playCount = 0;              // how many times played in this session
};

// POI detail for NAVIGATION events (v3.1 enhancement)
struct PoiDetail {
    std::string poiName;                // "楼外楼"
    std::string poiAddress;             // "杭州市西湖区..."
    std::string poiCategory;            // "restaurant" / "mall" / "park"
    GeoPoint poiGeo;
};

// Time reference parsed by NLU (v3.1)
struct TimeReference {
    std::string rawExpression;          // "上周" / "昨天" / "刚才"
    std::string resolvedPeriod;         // "relative_week" / "yesterday" / "recent_30min"
    Timestamp rangeStart;
    Timestamp rangeEnd;
};

// ============================================================
// Extended Memory Source Types (v3.1)
// ============================================================

// Memory source type extended for new memory types
enum class ExtendedMemorySourceType : int32_t {
    EMU = 0,
    SMK = 1,
    SKILL_PROTOTYPE = 2,
    SEMANTIC = 3,
    CONVERSATION = 4,                   // dialog memory
    VISUAL = 5,                         // visual memory
    PERSONAL_INFO = 6,                  // personal identity info
};

} // namespace neuromem
