#pragma once

#include <cstdint>
#include <cstdlib>
#include <string>

namespace neuromem {

// P1: CAR channel selection strategy (see docs/16 §7, docs/04 §4.2)
enum class RetrievalMode {
    HYBRID,            // adaptive fp-first; default benchmark path
    FINGERPRINT_FAST,  // fingerprint + keyword; skip vector for P99
    VECTOR_PRIMARY,    // always run vector (+ keyword)
    GRAPH_HEAVY,       // all channels + elevated graph fusion weight
};

RetrievalMode parseRetrievalMode(const std::string& value);
const char* retrievalModeToString(RetrievalMode mode);

// Platform-aware default data directory
inline std::string getDefaultDataDir() {
    // Check if running in test environment
    const char* testEnv = std::getenv("NEUROMEM_ENV");
    if (testEnv && std::string(testEnv) == "test") {
        // Use relative test directory for test environment
        return "./test/data";
    }
    
#ifdef __linux__
    return "/data/neuromem_secure";
#else
    // macOS / other dev platforms: use $HOME/neuromem_data
    const char* home = std::getenv("HOME");
    if (home) {
        return std::string(home) + "/neuromem_data";
    }
    return "./neuromem_data";
#endif
}

// Configuration structure matching neuromem.conf
struct Config {
    // [general]
    struct General {
        int32_t servicePort = 50051;
        std::string logLevel = "INFO";
        std::string logFile;
        std::string dataDir;

        General() : logFile(getDefaultDataDir() + "/audit/service.log"),
                    dataDir(getDefaultDataDir()) {}
    } general;

    // [perceptual_cache]
    struct PerceptualCache {
        int32_t l1Capacity = 1;
        int32_t l2Capacity = 3;
        int32_t l2TtlSeconds = 600;
        int32_t l3TtlSeconds = 3600;
        bool noisePrunerEnabled = true;
        float temperatureThresholdCelsius = 3.0f;
        float lightChangeThresholdPercent = 40.0f;
        float stressChangeThreshold = 0.5f;
    } perceptualCache;

    // [working_memory]
    struct WorkingMemory {
        int32_t maxRoundsFull = 1;
        int32_t maxRoundsSummary = 5;
        int32_t maxHoursTopic = 1;
        float skillConfidenceThreshold = 0.9f;
        float predictionErrorThreshold = 0.3f;
    } workingMemory;

    // [engram_lifecycle]
    struct EngramLifecycle {
        float initialStrengthUserAction = 0.8f;
        float initialStrengthSystemAccepted = 0.75f;
        float initialStrengthDialogMention = 0.7f;
        float initialStrengthVisualEvent = 0.6f;
        float initialStrengthSystemEvent = 0.5f;
        float emotionBoost = 0.1f;
        float stressBoost = 0.05f;
        float reinforceAccepted = 0.1f;
        float reinforceHighFrequency = 0.05f;
        float decayDaily = 0.01f;
        float decayIdle30d = 0.05f;
        int32_t consolidationMinEmuCount = 5;
        int32_t idleDaysThreshold = 30;
        float forgottenThreshold = 0.1f;
        float consolidationStrengthThreshold = 0.7f;
        int32_t consolidationMinFingerprint = 3;
    } engramLifecycle;

    // [dbscan]
    struct Dbscan {
        float eps = 0.3f;
        int32_t minSamples = 3;
        std::string metric = "euclidean";
        int32_t maxExecutionTimeMs = 1000;
        bool incrementalEnabled = true;
    } dbscan;

    // [entity_graph] — P0 Entity Graph Layer + CAR fourth channel
    struct EntityGraph {
        bool enabled = true;
        float graphWeight = 0.2f;
        int32_t maxHopDepth = 2;
        int32_t maxEntitiesPerQuery = 8;
    } entityGraph;

    // [car_retrieval]
    struct CarRetrieval {
        float fingerprintWeight = 0.25f;
        float keywordWeight = 0.25f;
        float vectorWeight = 0.30f;
        float graphWeight = 0.20f;
        float skillBoostFingerprint = 0.6f;
        float fuzzyBoostVector = 0.6f;
        float exactBoostKeyword = 0.5f;
        int32_t maxResults = 3;
        int32_t maxContextTokens = 200;
        int32_t retrievalTimeoutMs = 80;
        int32_t maxOrTokens = 6;  // Max tokens for OR-joined FTS5 query (CJK search)
        bool useRrfFusion = true;   // P1: RRF instead of pure linear fusion
        int32_t rrfK = 60;          // RRF constant (standard default)
        RetrievalMode retrievalMode = RetrievalMode::HYBRID;
    } carRetrieval;

    // [forgetting]
    struct Forgetting {
        int32_t scheduleHour = 2;
        int32_t scheduleMinute = 0;
        int32_t emuLowFreqTtlDays = 7;
        int32_t emuMidFreqTtlDays = 30;
        int32_t smkLowFreqTtlDays = 90;
        int32_t skillTtlDays = -1; // -1 means never expire
        int32_t backgroundCpuLimitPercent = 5;
    } forgetting;

    // [meta_memory]
    struct MetaMemory {
        float skillTrust = 0.95f;
        float smkTrust = 0.85f;
        float emuTrust = 0.6f;
        float conflictPenalty = 0.2f;
        // Reduced from 0.7 to 0.5 to better balance recall and precision
        // This allows more retrieval results to pass confidence gating
        // while still maintaining reasonable quality filtering
        float minConfidenceForAction = 0.5f;
    } metaMemory;

    // [security]
    struct Security {
        std::string encryptionAlgorithm = "AES-256-GCM";
        std::string hmacAlgorithm = "SHA256";
        bool hsmEnabled = false;
        std::string hsmKeyId = "neuromem_master_key";
        bool auditLogEnabled = true;
        bool complianceAutoExpire = true;
    } security;

    // [trip_flush]
    struct TripFlush {
        int32_t minTripDurationMinutes = 0;  // Set to 0 for benchmark/testing scenarios
        float minSpeedThresholdKmh = 3.0f;
        int32_t speedDurationSeconds = 60;
        int32_t flushTimeoutMs = 200;
        float minStrengthForFlush = 0.01f;  // Lower threshold for benchmark/testing scenarios
    } tripFlush;

    // [resource_limits]
    struct ResourceLimits {
        int64_t maxRamMb = 95;
        int64_t ramWarningMb = 90;
        int32_t maxCpuBackgroundPercent = 5;
        int32_t maxCpuPeakPercent = 25;
        int32_t maxDiskIoMbps = 10;
        int32_t watchdogIntervalSeconds = 30;
        int32_t maxEmuCacheSize = 5000;
    } resourceLimits;

    // [oem_adapter]
    struct OemAdapter {
        std::string adapterName = "default";
        std::string adapterConfig;
    } oemAdapter;

    // [skill_promotion]
    // Design doc §3.3: success_rate >= 0.9 AND trigger_count >= 10
    struct SkillPromotion {
        float minSuccessRate = 0.9f;
        int32_t minTriggerCount = 10;
    } skillPromotion;

    // [user_profile]
    struct UserProfile {
        float preferenceLearnRate = 0.3f;       // EMA α for confidence update
        float habitDecayDaily = 0.005f;         // daily strength decay for habits
        float habitRemoveThreshold = 0.05f;     // remove habit when strength < this
        float habitWeakThreshold = 0.2f;        // mark habit as WEAK below this
        int32_t maxRelationships = 20;          // max passengers per user
        int32_t relationshipExpiryDays = 180;   // remove if not seen for N days
        int32_t maxHabitsPerUser = 50;          // max habit patterns per user
        int32_t profileCacheSize = 10;          // LRU cache for recent user profiles
        float conflictFreezeHours = 24.0f;      // freeze preference after 5 conflicts
        int32_t maxConflictsBeforeFreeze = 5;   // conflict count threshold
        float preferenceEvolutionRatio = 0.3f;  // new SMK count / old obs to trigger evolution
        float initialConfidenceScale = 0.5f;    // scale factor for new preference confidence
        float evolutionConfidenceScale = 0.6f;  // scale factor for evolved preference confidence
        float carPreferenceBoost = 1.2f;        // CAR score boost when matching user preference
    } userProfile;

    // [conversation_memory]
    struct ConversationMemory {
        int32_t maxTurnsPerConversation = 100;  // max dialog turns to store
        int32_t maxConversationsPerUser = 500;  // max conversations per user
        float initialStrength = 0.7f;           // initial engram strength for dialog
        int32_t summaryMinTurns = 3;            // min turns before generating summary
        bool entityExtractionEnabled = true;    // extract entities from dialog
        int32_t maxEntitiesPerConversation = 50;
    } conversationMemory;

    // [visual_memory]
    struct VisualMemory {
        float initialStrengthObject = 0.6f;     // object placement events
        float initialStrengthActivity = 0.65f;  // cabin activity events
        float initialStrengthTraffic = 0.5f;    // traffic events
        float initialStrengthParking = 0.55f;   // parking events
        int32_t maxVisualMemoriesPerUser = 2000;
        int32_t objectRetentionDays = 30;       // how long to keep object placement records
        int32_t trafficRetentionDays = 7;       // traffic events expire faster
        int32_t parkingRetentionDays = 90;      // parking spots kept longer
    } visualMemory;

    // [introspection]
    struct Introspection {
        bool enabled = false;
        int32_t httpPort = 9090;
        std::string bindAddress = "127.0.0.1";
        int32_t maxTraceHistory = 200;
        int32_t sseIntervalMs = 2000;
        bool traceProcessContext = true;
        bool traceRetrieveMemory = true;
        bool traceProvideFeedback = true;
    } introspection;

    // [domain] — cockpit | robot profile overlays
    struct Domain {
        std::string name = "cockpit";  // cockpit | robot
        std::string attentionMapPath;  // optional JSON for AttentionGate overrides
        std::string actionsProfilePath;
        // Robot guest privacy: hours before GUEST_EXPIRED purge (0 = expire immediately)
        int32_t guestTtlHours = 72;
        // Rewrite robot userId to h|r|role|u tenant key on ingest
        bool tenantIsolation = true;
        // Host memories shared across robots in the same home (r:*); guests stay robot-bound
        bool shareHostAcrossRobots = true;
    } domain;
};

} // namespace neuromem
