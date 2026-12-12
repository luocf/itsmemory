#include "common/config.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace neuromem {

RetrievalMode parseRetrievalMode(const std::string& value) {
    std::string v = value;
    std::transform(v.begin(), v.end(), v.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (v == "fingerprint_fast" || v == "fingerprint" || v == "fast") {
        return RetrievalMode::FINGERPRINT_FAST;
    }
    if (v == "vector_primary" || v == "vector") {
        return RetrievalMode::VECTOR_PRIMARY;
    }
    if (v == "graph_heavy" || v == "graph") {
        return RetrievalMode::GRAPH_HEAVY;
    }
    return RetrievalMode::HYBRID;
}

const char* retrievalModeToString(RetrievalMode mode) {
    switch (mode) {
        case RetrievalMode::FINGERPRINT_FAST: return "fingerprint_fast";
        case RetrievalMode::VECTOR_PRIMARY: return "vector_primary";
        case RetrievalMode::GRAPH_HEAVY: return "graph_heavy";
        case RetrievalMode::HYBRID:
        default: return "hybrid";
    }
}

namespace {

// Trim whitespace from both ends of a string
std::string trim(const std::string& str) {
    auto start = str.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    auto end = str.find_last_not_of(" \t\r\n");
    return str.substr(start, end - start + 1);
}

// Parse a configuration file into section -> key -> value map
using ConfigMap = std::unordered_map<std::string, std::unordered_map<std::string, std::string>>;

ConfigMap parseConfigFile(const std::string& filePath) {
    ConfigMap configMap;
    std::ifstream file(filePath);
    if (!file.is_open()) {
        throw std::runtime_error("Cannot open config file: " + filePath);
    }

    std::string currentSection;
    std::string line;
    while (std::getline(file, line)) {
        line = trim(line);

        // Skip empty lines and comments
        if (line.empty() || line[0] == '#' || line[0] == ';') {
            continue;
        }

        // Section header
        if (line[0] == '[' && line.back() == ']') {
            currentSection = line.substr(1, line.size() - 2);
            continue;
        }

        // Key = Value
        auto equalsPos = line.find('=');
        if (equalsPos != std::string::npos) {
            std::string key = trim(line.substr(0, equalsPos));
            std::string value = trim(line.substr(equalsPos + 1));
            configMap[currentSection][key] = value;
        }
    }

    return configMap;
}

// Safe getters with defaults
std::string getString(const ConfigMap& map, const std::string& section,
                      const std::string& key, const std::string& defaultValue) {
    auto sectionIt = map.find(section);
    if (sectionIt == map.end()) return defaultValue;
    auto keyIt = sectionIt->second.find(key);
    if (keyIt == sectionIt->second.end()) return defaultValue;
    return keyIt->second;
}

int32_t getInt(const ConfigMap& map, const std::string& section,
               const std::string& key, int32_t defaultValue) {
    std::string value = getString(map, section, key, "");
    if (value.empty()) return defaultValue;
    try {
        return std::stoi(value);
    } catch (...) {
        return defaultValue;
    }
}

int64_t getInt64(const ConfigMap& map, const std::string& section,
                 const std::string& key, int64_t defaultValue) {
    std::string value = getString(map, section, key, "");
    if (value.empty()) return defaultValue;
    try {
        return std::stoll(value);
    } catch (...) {
        return defaultValue;
    }
}

float getFloat(const ConfigMap& map, const std::string& section,
               const std::string& key, float defaultValue) {
    std::string value = getString(map, section, key, "");
    if (value.empty()) return defaultValue;
    try {
        return std::stof(value);
    } catch (...) {
        return defaultValue;
    }
}

bool getBool(const ConfigMap& map, const std::string& section,
             const std::string& key, bool defaultValue) {
    std::string value = getString(map, section, key, "");
    if (value.empty()) return defaultValue;
    std::transform(value.begin(), value.end(), value.begin(), ::tolower);
    return (value == "true" || value == "1" || value == "yes");
}

} // anonymous namespace

Config loadConfig(const std::string& filePath) {
    Config config;
    ConfigMap map = parseConfigFile(filePath);

    // [general]
    config.general.servicePort = getInt(map, "general", "service_port", 50051);
    config.general.logLevel = getString(map, "general", "log_level", "INFO");
    config.general.logFile = getString(map, "general", "log_file",
                                       getDefaultDataDir() + "/audit/service.log");
    config.general.dataDir = getString(map, "general", "data_dir",
                                       getDefaultDataDir());

    // [perceptual_cache]
    config.perceptualCache.l1Capacity = getInt(map, "perceptual_cache", "l1_capacity", 1);
    config.perceptualCache.l2Capacity = getInt(map, "perceptual_cache", "l2_capacity", 3);
    config.perceptualCache.l2TtlSeconds = getInt(map, "perceptual_cache", "l2_ttl_seconds", 600);
    config.perceptualCache.l3TtlSeconds = getInt(map, "perceptual_cache", "l3_ttl_seconds", 3600);
    config.perceptualCache.noisePrunerEnabled = getBool(map, "perceptual_cache",
                                                        "noise_pruner_enabled", true);
    config.perceptualCache.temperatureThresholdCelsius = getFloat(map, "perceptual_cache",
                                                                  "temperature_threshold_celsius", 3.0f);
    config.perceptualCache.lightChangeThresholdPercent = getFloat(map, "perceptual_cache",
                                                                  "light_change_threshold_percent", 40.0f);
    config.perceptualCache.stressChangeThreshold = getFloat(map, "perceptual_cache",
                                                            "stress_change_threshold", 0.5f);

    // [working_memory]
    config.workingMemory.maxRoundsFull = getInt(map, "working_memory", "max_rounds_full", 1);
    config.workingMemory.maxRoundsSummary = getInt(map, "working_memory", "max_rounds_summary", 5);
    config.workingMemory.maxHoursTopic = getInt(map, "working_memory", "max_hours_topic", 1);
    config.workingMemory.skillConfidenceThreshold = getFloat(map, "working_memory",
                                                             "skill_confidence_threshold", 0.9f);
    config.workingMemory.predictionErrorThreshold = getFloat(map, "working_memory",
                                                             "prediction_error_threshold", 0.3f);

    // [engram_lifecycle]
    config.engramLifecycle.initialStrengthUserAction = getFloat(map, "engram_lifecycle",
                                                                "initial_strength_user_action", 0.8f);
    config.engramLifecycle.initialStrengthSystemAccepted = getFloat(map, "engram_lifecycle",
                                                                    "initial_strength_system_accepted", 0.75f);
    config.engramLifecycle.initialStrengthDialogMention = getFloat(map, "engram_lifecycle",
                                                                   "initial_strength_dialog_mention", 0.7f);
    config.engramLifecycle.initialStrengthVisualEvent = getFloat(map, "engram_lifecycle",
                                                                 "initial_strength_visual_event", 0.6f);
    config.engramLifecycle.initialStrengthSystemEvent = getFloat(map, "engram_lifecycle",
                                                                 "initial_strength_system_event", 0.5f);
    config.engramLifecycle.emotionBoost = getFloat(map, "engram_lifecycle", "emotion_boost", 0.1f);
    config.engramLifecycle.stressBoost = getFloat(map, "engram_lifecycle", "stress_boost", 0.05f);
    config.engramLifecycle.reinforceAccepted = getFloat(map, "engram_lifecycle",
                                                        "reinforce_accepted", 0.1f);
    config.engramLifecycle.reinforceHighFrequency = getFloat(map, "engram_lifecycle",
                                                             "reinforce_high_frequency", 0.05f);
    config.engramLifecycle.decayDaily = getFloat(map, "engram_lifecycle", "decay_daily", 0.01f);
    config.engramLifecycle.decayIdle30d = getFloat(map, "engram_lifecycle", "decay_idle_30d", 0.05f);
    config.engramLifecycle.consolidationMinEmuCount = getInt(map, "engram_lifecycle",
                                                             "consolidation_min_emu_count", 5);
    config.engramLifecycle.idleDaysThreshold = getInt(map, "engram_lifecycle",
                                                      "idle_days_threshold", 30);
    config.engramLifecycle.forgottenThreshold = getFloat(map, "engram_lifecycle",
                                                         "forgotten_threshold", 0.1f);
    config.engramLifecycle.consolidationStrengthThreshold = getFloat(map, "engram_lifecycle",
                                                                     "consolidation_strength_threshold", 0.7f);
    config.engramLifecycle.consolidationMinFingerprint = getInt(map, "engram_lifecycle",
                                                                "consolidation_min_fingerprint", 3);

    // [dbscan]
    config.dbscan.eps = getFloat(map, "dbscan", "eps", 0.3f);
    config.dbscan.minSamples = getInt(map, "dbscan", "min_samples", 3);
    config.dbscan.metric = getString(map, "dbscan", "metric", "euclidean");
    config.dbscan.maxExecutionTimeMs = getInt(map, "dbscan", "max_execution_time_ms", 1000);
    config.dbscan.incrementalEnabled = getBool(map, "dbscan", "incremental_enabled", true);

    // [entity_graph]
    config.entityGraph.enabled = getBool(map, "entity_graph", "enabled", true);
    config.entityGraph.graphWeight = getFloat(map, "entity_graph", "graph_weight", 0.2f);
    config.entityGraph.maxHopDepth = getInt(map, "entity_graph", "max_hop_depth", 2);
    config.entityGraph.maxEntitiesPerQuery =
        getInt(map, "entity_graph", "max_entities_per_query", 8);

    // [car_retrieval]
    config.carRetrieval.fingerprintWeight = getFloat(map, "car_retrieval", "fingerprint_weight", 0.25f);
    config.carRetrieval.keywordWeight = getFloat(map, "car_retrieval", "keyword_weight", 0.25f);
    config.carRetrieval.vectorWeight = getFloat(map, "car_retrieval", "vector_weight", 0.30f);
    config.carRetrieval.graphWeight = getFloat(map, "car_retrieval", "graph_weight", 0.20f);
    config.carRetrieval.skillBoostFingerprint = getFloat(map, "car_retrieval",
                                                         "skill_boost_fingerprint", 0.6f);
    config.carRetrieval.fuzzyBoostVector = getFloat(map, "car_retrieval", "fuzzy_boost_vector", 0.6f);
    config.carRetrieval.exactBoostKeyword = getFloat(map, "car_retrieval", "exact_boost_keyword", 0.5f);
    config.carRetrieval.maxResults = getInt(map, "car_retrieval", "max_results", 3);
    config.carRetrieval.maxContextTokens = getInt(map, "car_retrieval", "max_context_tokens", 200);
    config.carRetrieval.retrievalTimeoutMs = getInt(map, "car_retrieval", "retrieval_timeout_ms", 80);
    config.carRetrieval.useRrfFusion = getBool(map, "car_retrieval", "use_rrf_fusion", true);
    config.carRetrieval.rrfK = getInt(map, "car_retrieval", "rrf_k", 60);
    config.carRetrieval.retrievalMode =
        parseRetrievalMode(getString(map, "car_retrieval", "retrieval_mode", "hybrid"));

    // [forgetting]
    config.forgetting.scheduleHour = getInt(map, "forgetting", "schedule_hour", 2);
    config.forgetting.scheduleMinute = getInt(map, "forgetting", "schedule_minute", 0);
    config.forgetting.emuLowFreqTtlDays = getInt(map, "forgetting", "emu_low_freq_ttl_days", 7);
    config.forgetting.emuMidFreqTtlDays = getInt(map, "forgetting", "emu_mid_freq_ttl_days", 30);
    config.forgetting.smkLowFreqTtlDays = getInt(map, "forgetting", "smk_low_freq_ttl_days", 90);
    config.forgetting.skillTtlDays = getInt(map, "forgetting", "skill_ttl_days", -1);
    config.forgetting.backgroundCpuLimitPercent = getInt(map, "forgetting",
                                                         "background_cpu_limit_percent", 5);

    // [meta_memory]
    config.metaMemory.skillTrust = getFloat(map, "meta_memory", "skill_trust", 0.95f);
    config.metaMemory.smkTrust = getFloat(map, "meta_memory", "smk_trust", 0.85f);
    config.metaMemory.emuTrust = getFloat(map, "meta_memory", "emu_trust", 0.6f);
    config.metaMemory.conflictPenalty = getFloat(map, "meta_memory", "conflict_penalty", 0.2f);
    config.metaMemory.minConfidenceForAction = getFloat(map, "meta_memory",
                                                        "min_confidence_for_action", 0.5f);

    // [security]
    config.security.encryptionAlgorithm = getString(map, "security", "encryption_algorithm",
                                                    "AES-256-GCM");
    config.security.hmacAlgorithm = getString(map, "security", "hmac_algorithm", "SHA256");
    config.security.hsmEnabled = getBool(map, "security", "hsm_enabled", false);
    config.security.hsmKeyId = getString(map, "security", "hsm_key_id", "neuromem_master_key");
    config.security.auditLogEnabled = getBool(map, "security", "audit_log_enabled", true);
    config.security.complianceAutoExpire = getBool(map, "security", "compliance_auto_expire", true);

    // [trip_flush]
    config.tripFlush.minTripDurationMinutes = getInt(map, "trip_flush",
                                                     "min_trip_duration_minutes", 0);  // Default to 0 for benchmark/testing
    config.tripFlush.minSpeedThresholdKmh = getFloat(map, "trip_flush",
                                                      "min_speed_threshold_kmh", 3.0f);
    config.tripFlush.speedDurationSeconds = getInt(map, "trip_flush", "speed_duration_seconds", 60);
    config.tripFlush.flushTimeoutMs = getInt(map, "trip_flush", "flush_timeout_ms", 200);
    config.tripFlush.minStrengthForFlush = getFloat(map, "trip_flush",
                                                     "min_strength_for_flush", 0.01f);

    // [resource_limits]
    config.resourceLimits.maxRamMb = getInt64(map, "resource_limits", "max_ram_mb", 95);
    config.resourceLimits.ramWarningMb = getInt64(map, "resource_limits", "ram_warning_mb", 90);
    config.resourceLimits.maxCpuBackgroundPercent = getInt(map, "resource_limits",
                                                           "max_cpu_background_percent", 5);
    config.resourceLimits.maxCpuPeakPercent = getInt(map, "resource_limits",
                                                      "max_cpu_peak_percent", 25);
    config.resourceLimits.maxDiskIoMbps = getInt(map, "resource_limits", "max_disk_io_mbps", 10);
    config.resourceLimits.watchdogIntervalSeconds = getInt(map, "resource_limits",
                                                           "watchdog_interval_seconds", 30);

    // [oem_adapter]
    config.oemAdapter.adapterName = getString(map, "oem_adapter", "adapter_name", "default");
    config.oemAdapter.adapterConfig = getString(map, "oem_adapter", "adapter_config", "");

    // [skill_promotion]
    config.skillPromotion.minSuccessRate = getFloat(map, "skill_promotion",
                                                    "min_success_rate", 0.9f);
    config.skillPromotion.minTriggerCount = getInt(map, "skill_promotion",
                                                   "min_trigger_count", 10);

    // [introspection]
    config.introspection.enabled = getBool(map, "introspection", "enabled", false);
    config.introspection.httpPort = getInt(map, "introspection", "http_port", 9090);
    config.introspection.bindAddress = getString(map, "introspection", "bind_address", "127.0.0.1");
    config.introspection.maxTraceHistory = getInt(map, "introspection", "max_trace_history", 200);
    config.introspection.sseIntervalMs = getInt(map, "introspection", "sse_interval_ms", 2000);
    config.introspection.traceProcessContext = getBool(map, "introspection",
                                                       "trace_process_context", true);
    config.introspection.traceRetrieveMemory = getBool(map, "introspection",
                                                       "trace_retrieve_memory", true);
    config.introspection.traceProvideFeedback = getBool(map, "introspection",
                                                        "trace_provide_feedback", true);

    // [user_profile]
    config.userProfile.preferenceLearnRate = getFloat(map, "user_profile",
                                                      "preference_learn_rate", 0.3f);
    config.userProfile.habitDecayDaily = getFloat(map, "user_profile",
                                                   "habit_decay_daily", 0.005f);
    config.userProfile.habitRemoveThreshold = getFloat(map, "user_profile",
                                                        "habit_remove_threshold", 0.05f);
    config.userProfile.habitWeakThreshold = getFloat(map, "user_profile",
                                                      "habit_weak_threshold", 0.2f);
    config.userProfile.maxRelationships = getInt(map, "user_profile",
                                                  "max_relationships", 20);
    config.userProfile.relationshipExpiryDays = getInt(map, "user_profile",
                                                       "relationship_expiry_days", 180);
    config.userProfile.maxHabitsPerUser = getInt(map, "user_profile",
                                                  "max_habits_per_user", 50);
    config.userProfile.profileCacheSize = getInt(map, "user_profile",
                                                  "profile_cache_size", 10);
    config.userProfile.conflictFreezeHours = getFloat(map, "user_profile",
                                                       "conflict_freeze_hours", 24.0f);
    config.userProfile.maxConflictsBeforeFreeze = getInt(map, "user_profile",
                                                          "max_conflicts_before_freeze", 5);
    config.userProfile.preferenceEvolutionRatio = getFloat(map, "user_profile",
                                                            "preference_evolution_ratio", 0.3f);
    config.userProfile.initialConfidenceScale = getFloat(map, "user_profile",
                                                          "initial_confidence_scale", 0.5f);
    config.userProfile.evolutionConfidenceScale = getFloat(map, "user_profile",
                                                            "evolution_confidence_scale", 0.6f);
    config.userProfile.carPreferenceBoost = getFloat(map, "user_profile",
                                                      "car_preference_boost", 1.2f);

    // [domain]
    config.domain.name = getString(map, "domain", "name", "cockpit");
    config.domain.attentionMapPath =
        getString(map, "domain", "attention_map_path", "");
    config.domain.actionsProfilePath =
        getString(map, "domain", "actions_profile_path", "");
    config.domain.guestTtlHours =
        getInt(map, "domain", "guest_ttl_hours", 72);
    config.domain.tenantIsolation =
        getBool(map, "domain", "tenant_isolation", true);
    config.domain.shareHostAcrossRobots =
        getBool(map, "domain", "share_host_across_robots", true);

    return config;
}

Config loadConfigWithDefaults() {
    return Config{};
}

} // namespace neuromem
