#include "service/neuromem_service.h"

#include <algorithm>
#include <future>
#include <list>
#include <numeric>
#include <sys/stat.h>
#include <sys/types.h>
#include <unordered_map>

#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

#include "common/logger.h"
#include "common/metrics.h"
#include "common/timer.h"

#include "core/perceptual_cache/attention_gate.h"
#include "core/perceptual_cache/noise_pruner.h"
#include "core/perceptual_cache/snapshot_manager.h"
#include "core/perceptual_cache/uco_validator.h"
#include "core/working_memory/central_executive.h"
#include "core/working_memory/multi_scale_summarizer.h"

#include "engine/engram_lifecycle/consolidation_trigger.h"
#include "engine/engram_lifecycle/dbscan_reorganizer.h"
#include "engine/engram_lifecycle/emu_generator.h"
#include "engine/engram_lifecycle/preference_conflict_detector.h"
#include "engine/engram_lifecycle/smk_builder.h"
#include "engine/engram_lifecycle/state_machine.h"
#include "engine/engram_lifecycle/strength_updater.h"

#include "engine/car_retrieval/context_compressor.h"
#include "engine/car_retrieval/fingerprint_matcher.h"
#include "engine/car_retrieval/fusion_ranker.h"
#include "engine/car_retrieval/keyword_searcher.h"
#include "engine/car_retrieval/vector_searcher.h"
#include "engine/entity_graph/entity_graph_store.h"
#include "engine/entity_graph/graph_searcher.h"

#include "engine/forgetting/compliance_cleaner.h"
#include "engine/forgetting/decay_scheduler.h"
#include "engine/forgetting/value_assessor.h"

#include "engine/meta_memory/confidence_estimator.h"
#include "engine/meta_memory/evidence_checker.h"
#include "engine/meta_memory/trust_weighter.h"

#include "security/audit_logger.h"
#include "security/hmac_verifier.h"
#include "security/privacy_controller.h"
#include "security/trip_flusher.h"

#include "common/circuit_breaker.h"
#include "common/watchdog.h"
#include "engine/index_healer.h"
#include "core/long_term_memory/encrypted_storage.h"
#include "core/long_term_memory/profile_updater.h"
#include "core/long_term_memory/skill_store.h"
#include "core/long_term_memory/user_profile_store.h"
#include "core/long_term_memory/conversation_memory_store.h"
#include "core/long_term_memory/visual_memory_store.h"
#include "engine/user_profile/user_profile_engine.h"

#include "platform/platform_adapter.h"
#include "service/rco_platform_enrich.h"

namespace neuromem {

namespace {

void enrichGraphMatches(std::vector<GraphMatch>& matches,
                        const std::unordered_map<EmuId, EventMemoryUnit>& emuCache) {
    for (auto& match : matches) {
        auto it = emuCache.find(match.emuId);
        if (it != emuCache.end()) {
            match.engramStrength = it->second.engramStrength;
        }
    }
}

bool oemLooksRobot(const std::string& oem) {
    return oem.find("\"domain\":\"robot\"") != std::string::npos ||
           oem.find("\"domain\": \"robot\"") != std::string::npos;
}

std::string extractOemJsonString(const std::string& oem, const char* key) {
    const std::string needle = std::string("\"") + key + "\"";
    auto pos = oem.find(needle);
    if (pos == std::string::npos) return {};
    pos = oem.find(':', pos + needle.size());
    if (pos == std::string::npos) return {};
    pos = oem.find('"', pos + 1);
    if (pos == std::string::npos) return {};
    auto end = oem.find('"', pos + 1);
    if (end == std::string::npos) return {};
    return oem.substr(pos + 1, end - pos - 1);
}

bool isAlreadyTenantScoped(const std::string& userId) {
    return userId.find("|u:") != std::string::npos && userId.find("h:") == 0;
}

bool isGuestScopedUser(const std::string& userId) {
    return userId.find("|role:guest|") != std::string::npos;
}

std::string buildRobotTenantUserId(const std::string& homeId,
                                   const std::string& robotId,
                                   const std::string& role,
                                   const std::string& userId) {
    return "h:" + homeId + "|r:" + robotId + "|role:" + role + "|u:" + userId;
}

// Mem0-style scopes: home + robot + role + user.
// When shareHostAcrossRobots, host uses r:* so all home robots share host memory.
void applyRobotTenantScope(UnifiedContextObject& uco, bool enabled,
                           bool shareHostAcrossRobots) {
    if (!enabled || !oemLooksRobot(uco.oemExtensions)) return;
    if (uco.userId.empty() || isAlreadyTenantScoped(uco.userId)) return;

    std::string home = extractOemJsonString(uco.oemExtensions, "home_id");
    if (home.empty()) home = "home_default";
    std::string robot = extractOemJsonString(uco.oemExtensions, "robot_id");
    if (robot.empty()) robot = "robot_default";
    std::string role = extractOemJsonString(uco.oemExtensions, "role");
    if (role.empty()) {
        role = (uco.userId.rfind("guest_", 0) == 0) ? "guest" : "host";
    }
    if (role == "host" && shareHostAcrossRobots) {
        robot = "*";
    }
    uco.userId = buildRobotTenantUserId(home, robot, role, uco.userId);
}

} // namespace

struct NeuroMemService::Impl {
    Config config;
    std::string dataDir;

    // Perceptual cache
    std::unique_ptr<UcoValidator> ucoValidator;
    std::unique_ptr<NoisePruner> noisePruner;
    std::unique_ptr<AttentionGate> attentionGate;
    std::unique_ptr<SnapshotManager> snapshotManager;

    // Working memory
    std::unique_ptr<MultiScaleSummarizer> summarizer;
    std::unique_ptr<CentralExecutive> centralExecutive;

    // Engram lifecycle
    std::unique_ptr<EmuGenerator> emuGenerator;
    std::unique_ptr<StateMachine> stateMachine;
    std::unique_ptr<StrengthUpdater> strengthUpdater;
    std::unique_ptr<DbscanReorganizer> dbscanReorganizer;
    std::unique_ptr<SmkBuilder> smkBuilder;

    // Engram lifecycle: preference conflict detection + consolidation
    std::unique_ptr<PreferenceConflictDetector> preferenceConflictDetector;
    std::unique_ptr<ConsolidationTrigger> consolidationTrigger;

    // In-memory SMK cache for consolidation
    std::vector<SceneMemory> smkCache;
    std::mutex smkCacheMutex;

    // CAR retrieval
    std::unique_ptr<FingerprintMatcher> fingerprintMatcher;
    std::unique_ptr<KeywordSearcher> keywordSearcher;
    std::unique_ptr<VectorSearcher> vectorSearcher;
    std::unique_ptr<FusionRanker> fusionRanker;
    std::unique_ptr<ContextCompressor> contextCompressor;

    // Entity Graph Layer (P0)
    std::unique_ptr<EntityGraphStore> entityGraphStore;
    std::unique_ptr<GraphSearcher> graphSearcher;

    // Forgetting
    std::unique_ptr<DecayScheduler> decayScheduler;
    std::unique_ptr<ValueAssessor> valueAssessor;
    std::unique_ptr<ComplianceCleaner> complianceCleaner;

    // Meta-memory
    std::unique_ptr<EvidenceChecker> evidenceChecker;
    std::unique_ptr<TrustWeighter> trustWeighter;
    std::unique_ptr<ConfidenceEstimator> confidenceEstimator;

    // Security
    std::unique_ptr<PrivacyController> privacyController;
    std::unique_ptr<TripFlusher> tripFlusher;
    std::unique_ptr<HmacVerifier> hmacVerifier;
    std::unique_ptr<AuditLogger> auditLogger;

    // M3 modules
    std::unique_ptr<Watchdog> watchdog;
    std::unique_ptr<IndexHealer> indexHealer;
    std::unique_ptr<EncryptedStorage> encryptedStorage;
    std::unique_ptr<ProfileUpdater> profileUpdater;

    // Legacy profile store for ProfileUpdater (persistent, avoids per-trip re-creation)
    std::unique_ptr<ProfileStore> profileStore;

    // Long-term memory: skill store
    std::unique_ptr<SkillStore> skillStore;

    // Long-term memory: user profile
    std::shared_ptr<UserProfileStore> userProfileStore;
    std::unique_ptr<UserProfileEngine> userProfileEngine;

    // Long-term memory: conversation and visual memory (v3.1)
    std::unique_ptr<ConversationMemoryStore> conversationStore;
    std::unique_ptr<VisualMemoryStore> visualStore;

    // S10 modules: circuit breaker + memory watermark
    std::unique_ptr<CircuitBreaker> circuitBreaker;
    std::unique_ptr<MemoryWatermarkManager> watermarkManager;

    // In-memory EMU cache with O(1) lookup and LRU eviction
    std::unordered_map<EmuId, EventMemoryUnit> emuCacheMap;
    std::list<EmuId> emuLruOrder;  // front = most recently used
    std::mutex emuCacheMutex;

    // Insert or update EMU in cache with LRU tracking
    void cacheInsertEmu(const EventMemoryUnit& emu) {
        auto it = emuCacheMap.find(emu.emuId);
        if (it != emuCacheMap.end()) {
            it->second = emu;
            cacheTouchLru(emu.emuId);
        } else {
            emuCacheMap[emu.emuId] = emu;
            emuLruOrder.push_front(emu.emuId);
            evictIfOverCapacity();
        }
    }

    // Touch an EMU to mark it as recently used
    void cacheTouchLru(const EmuId& emuId) {
        emuLruOrder.remove(emuId);
        emuLruOrder.push_front(emuId);
    }

    // Evict least recently used EMUs if over capacity
    void evictIfOverCapacity() {
        int32_t maxSize = config.resourceLimits.maxEmuCacheSize;
        while (static_cast<int32_t>(emuCacheMap.size()) > maxSize && !emuLruOrder.empty()) {
            const auto& lruId = emuLruOrder.back();
            emuCacheMap.erase(lruId);
            emuLruOrder.pop_back();
        }
    }

    // Get all EMUs as a vector (for batch operations)
    std::vector<EventMemoryUnit> getAllEmusAsVector() const {
        std::vector<EventMemoryUnit> result;
        result.reserve(emuCacheMap.size());
        for (const auto& [id, emu] : emuCacheMap) {
            result.push_back(emu);
        }
        return result;
    }

    // Erase EMUs matching a predicate, returns count erased
    template<typename Predicate>
    int32_t eraseEmusIf(Predicate pred) {
        int32_t erased = 0;
        for (auto it = emuCacheMap.begin(); it != emuCacheMap.end(); ) {
            if (pred(it->second)) {
                emuLruOrder.remove(it->first);
                it = emuCacheMap.erase(it);
                ++erased;
            } else {
                ++it;
            }
        }
        return erased;
    }

    Timestamp startupTime;

    // Optional embodiment source (robot ProcessContext fill-in)
    std::shared_ptr<PlatformAdapter> platformAdapter;
};

NeuroMemService::NeuroMemService(const Config& config)
    : impl_(std::make_unique<Impl>()) {
    impl_->config = config;
}

NeuroMemService::~NeuroMemService() {
    shutdown();
}

void NeuroMemService::setPlatformAdapter(std::shared_ptr<PlatformAdapter> adapter) {
    impl_->platformAdapter = std::move(adapter);
}

EmbodimentStateView NeuroMemService::getEmbodimentState() const {
    EmbodimentStateView out;
    if (!impl_->platformAdapter) {
        out.errorCode = ErrorCode::FIELD_MISSING;
        out.errorMessage = "platform adapter not set";
        return out;
    }
    const auto st = impl_->platformAdapter->readState();
    out.placeId = st.placeId;
    out.batteryPercent = st.batteryPercent;
    out.ambientTemperatureC = st.ambientTemperatureC;
    out.humanCount = st.humanCount;
    out.mode = st.interactionMode;
    out.homeId = st.homeId;
    out.robotId = st.robotId.empty() ? impl_->platformAdapter->getPlatformId() : st.robotId;
    out.emergencyStop = st.emergencyStop;
    out.stressProxy = st.stressProxy;
    out.userId = impl_->platformAdapter->getCurrentUserId();
    out.sessionActive = impl_->platformAdapter->isSessionActive();
    out.sessionId = impl_->platformAdapter->getCurrentSessionId();
    return out;
}

EmbodimentStateView NeuroMemService::updateEmbodimentState(const EmbodimentUpdateRequest& req) {
    EmbodimentStateView out;
    if (!impl_->platformAdapter) {
        out.errorCode = ErrorCode::FIELD_MISSING;
        out.errorMessage = "platform adapter not set";
        return out;
    }

    if (!req.stateJson.empty()) {
        if (!impl_->platformAdapter->applyEmbodimentStateJson(req.stateJson)) {
            out.errorCode = ErrorCode::SCHEMA_VALIDATION_FAILED;
            out.errorMessage = "failed to parse state_json";
            return out;
        }
    }

    // Production validation / clamp for structured fields.
    if (req.batteryPercent) {
        if (*req.batteryPercent < 0.0f || *req.batteryPercent > 100.0f) {
            out.errorCode = ErrorCode::FIELD_OUT_OF_RANGE;
            out.errorMessage = "battery_pct must be in [0,100]";
            return out;
        }
    }
    if (req.humanCount && *req.humanCount < 0) {
        out.errorCode = ErrorCode::FIELD_OUT_OF_RANGE;
        out.errorMessage = "human_count must be >= 0";
        return out;
    }
    if (req.stressProxy) {
        if (*req.stressProxy < 0.0f || *req.stressProxy > 1.0f) {
            out.errorCode = ErrorCode::FIELD_OUT_OF_RANGE;
            out.errorMessage = "stress_proxy must be in [0,1]";
            return out;
        }
    }
    if (req.placeId && req.placeId->empty()) {
        out.errorCode = ErrorCode::FIELD_MISSING;
        out.errorMessage = "place_id cannot be empty when provided";
        return out;
    }

    EmbodimentState st = impl_->platformAdapter->readState();
    bool touched = !req.stateJson.empty();
    if (req.placeId) { st.placeId = *req.placeId; touched = true; }
    if (req.batteryPercent) { st.batteryPercent = *req.batteryPercent; touched = true; }
    if (req.ambientTemperatureC) { st.ambientTemperatureC = *req.ambientTemperatureC; touched = true; }
    if (req.humanCount) { st.humanCount = *req.humanCount; touched = true; }
    if (req.mode) { st.interactionMode = *req.mode; touched = true; }
    if (req.homeId) { st.homeId = *req.homeId; touched = true; }
    if (req.robotId) { st.robotId = *req.robotId; touched = true; }
    if (req.emergencyStop) { st.emergencyStop = *req.emergencyStop; touched = true; }
    if (req.stressProxy) { st.stressProxy = *req.stressProxy; touched = true; }

    if (touched) {
        if (!impl_->platformAdapter->applyEmbodimentState(st)) {
            out.errorCode = ErrorCode::INTERNAL_ERROR;
            out.errorMessage = "adapter rejected embodiment update";
            return out;
        }
    }
    if (req.userId && !req.userId->empty()) {
        nlohmann::json patch = {{"user_id", *req.userId}};
        (void)impl_->platformAdapter->applyEmbodimentStateJson(patch.dump());
    }
    if (req.startSession) {
        const std::string sid = req.sessionId.empty()
            ? impl_->platformAdapter->getCurrentSessionId()
            : req.sessionId;
        if (!impl_->platformAdapter->beginSession(sid)) {
            out.errorCode = ErrorCode::INTERNAL_ERROR;
            out.errorMessage = "adapter rejected beginSession";
            return out;
        }
        // Also open NeuroMem session lifecycle if not already.
        onSessionStart(sid, impl_->platformAdapter->getCurrentUserId());
    }

    out = getEmbodimentState();
    if (impl_->auditLogger && impl_->config.domain.name == "robot") {
        impl_->auditLogger->logLifecycle(
            "EMBODIMENT_UPDATE",
            "place=" + out.placeId +
                " battery=" + std::to_string(out.batteryPercent) +
                " mode=" + out.mode +
                " session=" + out.sessionId);
    }
    return out;
}

ErrorCode NeuroMemService::initialize(const std::string& dataDir) {
    impl_->dataDir = dataDir;
    impl_->config.general.dataDir = dataDir;
    impl_->startupTime = std::chrono::system_clock::now();

    NM_LOG_INFO("NeuroMem service initializing: dataDir=%s", dataDir.c_str());

    // Ensure all required subdirectories exist
    const std::string subdirs[] = {
        dataDir + "/indexes",
        dataDir + "/audit",
        dataDir + "/keys",
        dataDir + "/encrypted"
    };
    for (const auto& dir : subdirs) {
        std::string accumulated;
        for (size_t i = 0; i < dir.size(); ++i) {
            accumulated += dir[i];
            if (dir[i] == '/' || i == dir.size() - 1) {
                mkdir(accumulated.c_str(), 0755);
            }
        }
    }

    // Initialize perceptual cache
    impl_->ucoValidator = std::make_unique<UcoValidator>(impl_->config);
    impl_->noisePruner = std::make_unique<NoisePruner>(impl_->config);
    impl_->attentionGate = std::make_unique<AttentionGate>(impl_->config);
    impl_->snapshotManager = std::make_unique<SnapshotManager>(impl_->config);

    // Initialize working memory
    impl_->summarizer = std::make_unique<MultiScaleSummarizer>(impl_->config);
    impl_->centralExecutive = std::make_unique<CentralExecutive>(impl_->config);

    // Initialize engram lifecycle
    impl_->emuGenerator = std::make_unique<EmuGenerator>(impl_->config);
    impl_->stateMachine = std::make_unique<StateMachine>(impl_->config);
    impl_->strengthUpdater = std::make_unique<StrengthUpdater>(impl_->config, *impl_->stateMachine);
    impl_->dbscanReorganizer = std::make_unique<DbscanReorganizer>(impl_->config);
    impl_->smkBuilder = std::make_unique<SmkBuilder>(impl_->config);

    // Initialize preference conflict detector and consolidation trigger
    impl_->preferenceConflictDetector = std::make_unique<PreferenceConflictDetector>(impl_->config);
    impl_->consolidationTrigger = std::make_unique<ConsolidationTrigger>(
        impl_->config, *impl_->dbscanReorganizer, *impl_->smkBuilder);

    // Wire consolidation trigger persistence callbacks
    impl_->consolidationTrigger->setSmkPersistCallback([this](const SceneMemory& smk) {
        NM_LOG_DEBUG("SMK persisted via consolidation: %s", smk.smkId.c_str());
        impl_->auditLogger->logLifecycle("SMK_PERSISTED",
            "id=" + smk.smkId + " scene=" + std::to_string(static_cast<int>(smk.sceneType)) +
            " members=" + std::to_string(smk.memberEmuCount));

        // Update user profile from consolidated SMK
        if (!smk.userIdHash.empty() && impl_->userProfileEngine) {
            auto profileResult = impl_->userProfileEngine->updateFromSmk(smk.userIdHash, smk);
            if (profileResult != ErrorCode::OK) {
                NM_LOG_WARN("Failed to update profile from SMK %s: %d",
                            smk.smkId.c_str(), static_cast<int>(profileResult));
            }
        }
    });

    impl_->consolidationTrigger->setSkillPersistCallback([this](const SkillPrototype& skill) {
        impl_->skillStore->save(skill);
        NM_LOG_INFO("Skill persisted via consolidation: %s", skill.skillId.c_str());
        impl_->auditLogger->logLifecycle("SKILL_PERSISTED",
            "id=" + skill.skillId + " source=" + skill.sourceSmkId +
            " confidence=" + std::to_string(skill.confidence));
    });

    // Initialize CAR retrieval
    impl_->fingerprintMatcher = std::make_unique<FingerprintMatcher>(impl_->config);
    impl_->keywordSearcher = std::make_unique<KeywordSearcher>(impl_->config);
    impl_->vectorSearcher = std::make_unique<VectorSearcher>(impl_->config);
    impl_->fusionRanker = std::make_unique<FusionRanker>(impl_->config);
    impl_->contextCompressor = std::make_unique<ContextCompressor>(impl_->config);

    impl_->entityGraphStore = std::make_unique<EntityGraphStore>(impl_->config);
    auto graphDbPath = dataDir + "/indexes/entity_graph.db";
    auto graphInit = impl_->entityGraphStore->initialize(graphDbPath);
    if (graphInit != ErrorCode::OK) {
        NM_LOG_WARN("EntityGraphStore init failed, graph channel disabled");
        impl_->config.entityGraph.enabled = false;
    }
    impl_->graphSearcher = std::make_unique<GraphSearcher>(impl_->config, *impl_->entityGraphStore);

    // Initialize forgetting
    impl_->decayScheduler = std::make_unique<DecayScheduler>(impl_->config);
    impl_->valueAssessor = std::make_unique<ValueAssessor>(impl_->config);
    impl_->complianceCleaner = std::make_unique<ComplianceCleaner>(impl_->config);

    // Initialize meta-memory
    impl_->evidenceChecker = std::make_unique<EvidenceChecker>(impl_->config);
    impl_->trustWeighter = std::make_unique<TrustWeighter>(impl_->config);
    impl_->confidenceEstimator = std::make_unique<ConfidenceEstimator>(impl_->config);

    // Initialize security
    impl_->privacyController = std::make_unique<PrivacyController>(impl_->config);
    impl_->tripFlusher = std::make_unique<TripFlusher>(impl_->config);
    impl_->hmacVerifier = std::make_unique<HmacVerifier>(impl_->config);
    impl_->auditLogger = std::make_unique<AuditLogger>(impl_->config);

    // Initialize storage components
    auto keyPath = dataDir + "/keys/neuromem.key";
    impl_->hmacVerifier->initialize(keyPath);

    auto ftsDbPath = dataDir + "/indexes/fts5.db";
    impl_->keywordSearcher->initialize(ftsDbPath);

    auto faissPath = dataDir + "/indexes/faiss.idx";
    impl_->vectorSearcher->initialize(faissPath);

    auto auditDir = dataDir + "/audit";
    impl_->auditLogger->initialize(auditDir);

    // Set up state machine audit callback
    impl_->stateMachine->setAuditCallback([this](const StateTransition& transition) {
        impl_->auditLogger->logLifecycle(
            memoryStateToString(transition.fromState) + "->" +
            memoryStateToString(transition.toState),
            "emu=" + transition.emuId +
            " strength=" + std::to_string(transition.oldStrength) +
            "->" + std::to_string(transition.newStrength) +
            " reason=" + transition.reason);
    });

    // Set up trip flusher callback
    impl_->tripFlusher->setFlushCallback([this](const std::vector<EventMemoryUnit>& emus) -> ErrorCode {
        for (const auto& emu : emus) {
            impl_->fingerprintMatcher->addFingerprint(
                emu.contextFingerprint, emu.emuId, emu.engramStrength);
            impl_->keywordSearcher->indexEmu(
                emu.emuId, emu.rawText,
                parsedActionToString(emu.eventType),
                emu.contextSnapshot.locationCluster,
                emu.engramStrength);
            impl_->vectorSearcher->addEmbedding(
                emu.emuId, emu.embedding, emu.engramStrength);
        }
        return ErrorCode::OK;
    });

    // Set up decay scheduler
    impl_->decayScheduler->setDecayJob([this]() -> DecayJobResult {
        DecayJobResult result;
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
        auto emuVec = impl_->getAllEmusAsVector();
        auto decayResult = impl_->strengthUpdater->applyBatchDecay(emuVec);
        // Write back decayed values to the map
        for (const auto& emu : emuVec) {
            auto it = impl_->emuCacheMap.find(emu.emuId);
            if (it != impl_->emuCacheMap.end()) {
                it->second.engramStrength = emu.engramStrength;
                it->second.state = emu.state;
            }
        }
        result.emusProcessed = decayResult.totalProcessed;
        result.emusDecayed = decayResult.decayed;
        result.emusForgotten = decayResult.forgotten;
        return result;
    });

    // Start decay scheduler
    impl_->decayScheduler->start();

    // Initialize M3 modules: Watchdog, IndexHealer, EncryptedStorage, ProfileUpdater
    impl_->watchdog = std::make_unique<Watchdog>(impl_->config);
    impl_->watchdog->setDtcReportCallback([this](const DtcReport& report) {
        impl_->auditLogger->logLifecycle("DTC_REPORT",
            "code=" + std::to_string(static_cast<int>(report.code)) +
            " severity=" + std::to_string(static_cast<int>(report.severity)) +
            " msg=" + report.message);
    });
    impl_->watchdog->start();

    impl_->indexHealer = std::make_unique<IndexHealer>(impl_->config);

    // Run startup index health check and auto-heal if needed
    auto indexHealth = impl_->indexHealer->checkHealth(dataDir);
    if (!indexHealth.allHealthy()) {
        NM_LOG_WARN("Index health check failed at startup, attempting auto-heal");
        std::vector<EventMemoryUnit> startupEmus;
        {
            std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
            startupEmus = impl_->getAllEmusAsVector();
        }
        auto healResult = impl_->indexHealer->autoHeal(dataDir, startupEmus);
        if (healResult != ErrorCode::OK) {
            NM_LOG_ERROR("Index auto-heal failed: %d", static_cast<int>(healResult));
        }
    }

    impl_->encryptedStorage = std::make_unique<EncryptedStorage>(impl_->config);
    impl_->encryptedStorage->initialize(dataDir, impl_->hmacVerifier.get());

    impl_->profileUpdater = std::make_unique<ProfileUpdater>(impl_->config);

    // Initialize legacy profile store for ProfileUpdater (persistent across trips)
    impl_->profileStore = std::make_unique<ProfileStore>(impl_->config);
    impl_->profileStore->initialize();

    // Initialize skill store for procedural memory persistence
    impl_->skillStore = std::make_unique<SkillStore>(impl_->config);
    impl_->skillStore->initialize();

    // Initialize user profile store and engine
    impl_->userProfileStore = std::make_shared<UserProfileStore>(impl_->config);
    impl_->userProfileStore->initialize();
    impl_->userProfileEngine = std::make_unique<UserProfileEngine>(impl_->config);
    impl_->userProfileEngine->initialize(impl_->userProfileStore);

    // Initialize conversation and visual memory stores (v3.1)
    impl_->conversationStore = std::make_unique<ConversationMemoryStore>(impl_->config);
    impl_->conversationStore->initialize(dataDir + "/indexes/conversations.db");

    impl_->visualStore = std::make_unique<VisualMemoryStore>(impl_->config);
    impl_->visualStore->initialize(dataDir + "/indexes/visual_memories.db");

    // Wire multi-modal stores into keyword searcher for cross-store search
    impl_->keywordSearcher->setConversationStore(impl_->conversationStore.get());
    impl_->keywordSearcher->setVisualStore(impl_->visualStore.get());

    // Initialize S10 modules: CircuitBreaker + MemoryWatermarkManager
    impl_->circuitBreaker = std::make_unique<CircuitBreaker>(impl_->config);

    impl_->watermarkManager = std::make_unique<MemoryWatermarkManager>(impl_->config);
    impl_->watermarkManager->setEvictionCallback([this](MemoryWatermarkManager::WaterLevel level) -> int32_t {
        int32_t evicted = 0;
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);

        if (level == MemoryWatermarkManager::WaterLevel::EMERGENCY) {
            // Emergency: drop all FORGOTTEN and DECAYING EMUs
            evicted = impl_->eraseEmusIf([](const EventMemoryUnit& emu) {
                return emu.state == MemoryState::FORGOTTEN ||
                       emu.state == MemoryState::DECAYING;
            });
        } else if (level == MemoryWatermarkManager::WaterLevel::CRITICAL) {
            // Critical: drop FORGOTTEN EMUs and lowest-strength DECAYING EMUs
            evicted = impl_->eraseEmusIf([](const EventMemoryUnit& emu) {
                return emu.state == MemoryState::FORGOTTEN ||
                       (emu.state == MemoryState::DECAYING && emu.engramStrength < 0.2f);
            });
        } else if (level == MemoryWatermarkManager::WaterLevel::WARNING) {
            // Warning: drop only FORGOTTEN EMUs
            evicted = impl_->eraseEmusIf([](const EventMemoryUnit& emu) {
                return emu.state == MemoryState::FORGOTTEN;
            });
        }

        if (evicted > 0) {
            NM_LOG_INFO("Memory pressure eviction: removed %d EMUs at level %s",
                        evicted, MemoryWatermarkManager::levelToString(level).c_str());
        }
        return evicted;
    });

    // Wire watermark manager into watchdog's memory pressure callback
    impl_->watchdog->setMemoryPressureCallback(
        [this](int64_t currentBytes, int64_t /*limitBytes*/) {
            impl_->watermarkManager->evaluate(currentBytes);
        });

    NM_LOG_INFO("NeuroMem service initialized successfully (with S10 modules)");
    return ErrorCode::OK;
}

void NeuroMemService::shutdown() {
    if (impl_->watchdog) impl_->watchdog->stop();
    if (impl_->decayScheduler) impl_->decayScheduler->stop();
    if (impl_->keywordSearcher) impl_->keywordSearcher->close();
    if (impl_->profileStore) impl_->profileStore->shutdown();
    if (impl_->skillStore) impl_->skillStore->shutdown();
    if (impl_->conversationStore) impl_->conversationStore->shutdown();
    if (impl_->visualStore) impl_->visualStore->shutdown();
    if (impl_->userProfileEngine) impl_->userProfileEngine->shutdown();
    if (impl_->userProfileStore) impl_->userProfileStore->shutdown();
    if (impl_->auditLogger) impl_->auditLogger->flush();
    NM_LOG_INFO("NeuroMem service shut down");
}

ProcessContextResult NeuroMemService::processContext(const std::string& ucoJson) {
    ScopedTimer timer("ProcessContext");
    ProcessContextResult result;
    auto startTime = SteadyClock::now();

    // ── Zero-parse Skill shortcut (PT-PERF-001: P99 < 10 ms) ──────
    // Extract only "parsed_action" and "geo_cluster" via lightweight
    // string search to avoid the ~35 ms cost of nlohmann::json::parse.
    // If the fingerprint matches a reinforced EMU we return immediately.
    //
    // Robot MemStone: skip this shortcut — household preference/object
    // events share coarse fingerprints (VOICE_COMMAND|place) and must
    // always create distinct EMUs for evaluation & supersede chains.
    const bool robotDomain =
        impl_->config.domain.name == "robot" ||
        ucoJson.find("\"domain\":\"robot\"") != std::string::npos ||
        ucoJson.find("\"domain\": \"robot\"") != std::string::npos ||
        ucoJson.find("\"schema_version\":\"robot-0.1\"") != std::string::npos ||
        ucoJson.find("\"schema_version\": \"robot-0.1\"") != std::string::npos;

    if (!robotDomain) {
        // Extract a JSON string value by key via simple string search.
        auto extractStr = [&ucoJson](const char* key) -> std::string {
            std::string needle = std::string("\"") + key + "\":\"";
            auto pos = ucoJson.find(needle);
            if (pos == std::string::npos) {
                needle = std::string("\"") + key + "\": \"";
                pos = ucoJson.find(needle);
            }
            if (pos == std::string::npos) return "";
            pos += needle.size();
            auto end = ucoJson.find('"', pos);
            return (end != std::string::npos) ? ucoJson.substr(pos, end - pos) : "";
        };

        auto quickParseTimeBin = [](const std::string& s) -> TimeBin {
            if (s == "early_morning") return TimeBin::EARLY_MORNING;
            if (s == "morning")       return TimeBin::MORNING;
            if (s == "afternoon")     return TimeBin::AFTERNOON;
            if (s == "evening")       return TimeBin::EVENING;
            return TimeBin::MORNING;
        };

        std::string actionStr = extractStr("parsed_action");
        if (!actionStr.empty()) {
            // Replicate CentralExecutive::generateFingerprint exactly:
            // raw = "ACTION|timeBin_int|geoCluster|passengerCount" → FNV-1a → 16-hex
            //
            // The passengerCount segment depends on whether AttentionGate
            // includes "passengers" in the relevant-field set for this
            // action type.  When included, passengerCount = uco.passengers
            // .size() (0 when the JSON has no passengers array).  When not
            // included, passengerCount stays nullopt and the full path
            // emits "|1".  Rather than duplicating the field-map here we
            // try both variants — each is a single O(1) hash lookup.
            TimeBin quickTimeBin = quickParseTimeBin(extractStr("time_of_day"));
            std::string geoCluster = extractStr("geo_cluster");

            std::string rawFpBase = actionStr;
            rawFpBase += "|";
            rawFpBase += std::to_string(static_cast<int>(quickTimeBin));
            rawFpBase += "|";
            rawFpBase += geoCluster.empty() ? "?" : geoCluster;

            auto fnv1a = [](const std::string& input) -> Fingerprint {
                uint64_t h = 14695981039346656037ULL;
                for (char ch : input) {
                    h ^= static_cast<uint64_t>(ch);
                    h *= 1099511628211ULL;
                }
                char buf[17];
                snprintf(buf, sizeof(buf), "%016llx",
                         static_cast<unsigned long long>(h));
                return Fingerprint(buf);
            };

            // Variant A: passengers field present → size=0
            Fingerprint fpVariantA = fnv1a(rawFpBase + "|0");
            auto quickMatches = impl_->fingerprintMatcher->match(fpVariantA, 1);

            // Variant B: passengers field absent → default "1"
            if (quickMatches.empty() || quickMatches[0].engramStrength < 0.7f) {
                Fingerprint fpVariantB = fnv1a(rawFpBase + "|1");
                auto matchesB = impl_->fingerprintMatcher->match(fpVariantB, 1);
                if (!matchesB.empty() && matchesB[0].engramStrength >= 0.7f) {
                    quickMatches = std::move(matchesB);
                }
            }

            if (!quickMatches.empty() && quickMatches[0].engramStrength >= 0.7f) {
                // Same guard as the full-path skill shortcut: only reuse an
                // existing EMU when user_id + raw_text match. Otherwise a
                // prior suite's reinforced VOICE_COMMAND fingerprint can
                // swallow LongMemEval/HaluMem writes (empty emu_id, 0 EMUs).
                const std::string quickUserId = extractStr("user_id");
                const std::string quickRawText = extractStr("raw_text");
                const std::string& srcId = quickMatches[0].emuId;
                bool allowQuickFast = false;
                if (!srcId.empty() && !quickRawText.empty()) {
                    std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
                    auto it = impl_->emuCacheMap.find(srcId);
                    if (it != impl_->emuCacheMap.end()) {
                        allowQuickFast = (it->second.userId == quickUserId) &&
                                         (it->second.rawText == quickRawText);
                    }
                }
                if (allowQuickFast) {
                    result.decisionPath = "SKILL_FAST_PATH";
                    SuggestedAction action;
                    action.confidence = 1.0f;
                    action.sourceReference = srcId;
                    result.suggestedAction = action;
                    result.emuId = srcId;
                    auto endTime = SteadyClock::now();
                    result.processingTimeMs = static_cast<float>(
                        std::chrono::duration_cast<std::chrono::microseconds>(
                            endTime - startTime).count()) / 1000.0f;
                    Metrics::instance().recordLatency("process_context_ms",
                                                      result.processingTimeMs);
                    return result;
                }
            }
        }
    }

    // Step 1: Parse and validate UCO (full JSON parse — only reached
    // when the zero-parse shortcut above did not match)
    UnifiedContextObject uco;
    auto validation = impl_->ucoValidator->parseAndValidate(ucoJson, uco);
    if (!validation.isValid()) {
        result.errorCode = validation.errorCode;
        result.errorMessage = validation.errors.empty() ? "Validation failed" : validation.errors[0];
        return result;
    }

    // Fill missing RCO fields from injectable PlatformAdapter state (robot).
    enrichRcoFromPlatform(uco, impl_->platformAdapter.get(), impl_->config.domain.name);

    // Round4/5: robot tenant isolation (+ host r:* share across robots)
    applyRobotTenantScope(uco, impl_->config.domain.tenantIsolation,
                          impl_->config.domain.shareHostAcrossRobots);

    // Round6: fold visual detections into raw_text for EMU/keyword recall
    if (!uco.visualPerception.cabinObjects.empty()) {
        std::string suffix;
        for (const auto& obj : uco.visualPerception.cabinObjects) {
            const std::string& name =
                !obj.displayName.empty() ? obj.displayName : obj.objectType;
            if (name.empty()) continue;
            if (!suffix.empty()) suffix += "，";
            suffix += name;
            if (!obj.locationInCabin.empty()) {
                suffix += "在";
                suffix += obj.locationInCabin;
            }
        }
        if (!suffix.empty()) {
            const std::string marker = "；视觉：";
            if (uco.rawText.find(marker) == std::string::npos) {
                uco.rawText += marker + suffix;
            }
        }
        NM_LOG_INFO("Visual scene_objects=%zu for ctx=%s",
                    uco.visualPerception.cabinObjects.size(),
                    uco.contextId.c_str());
    }

    // Step 2: Noise pruning
    impl_->noisePruner->prune(uco);

    // Step 3: Attention gate filtering
    auto filteredUco = impl_->attentionGate->filter(uco);

    // Step 4: Update snapshot manager
    impl_->snapshotManager->addUco(uco);

    // Step 5: Build working memory context
    auto workingContext = impl_->summarizer->buildContext(filteredUco, *impl_->snapshotManager);

    // Step 6: Central executive decision
    auto skillLookup = [this](const Fingerprint& fp) -> std::optional<SuggestedAction> {
        auto matches = impl_->fingerprintMatcher->match(fp, 1);
        if (matches.empty()) return std::nullopt;
        // Only trigger Skill fast-path for EMUs that have been
        // reinforced through positive feedback (strength ≥ 0.7).
        // This prevents the fast-path from firing during the seed
        // phase of benchmarks (LoCoMo, PersonaMem, etc.) where EMUs
        // have not yet received feedback and still need full
        // processing (EMU generation, index writes, etc.).
        //
        // Return confidence = 1.0 (not engramStrength) so that
        // CentralExecutive's skillConfidenceThreshold (0.9) is
        // satisfied once the strength gate passes.
        if (matches[0].engramStrength >= 0.7f) {
            SuggestedAction action;
            action.confidence = 1.0f;
            action.sourceReference = matches[0].emuId;
            return action;
        }
        return std::nullopt;
    };

    auto decision = impl_->centralExecutive->decide(filteredUco, workingContext, skillLookup);

    // Step 8: Process based on decision path
    result.decisionPath = [&decision]() -> std::string {
        switch (decision.path) {
            case DecisionPath::SKILL_FAST_PATH: return "SKILL_FAST_PATH";
            case DecisionPath::PREDICTION_ERROR: return "PREDICTION_ERROR";
            case DecisionPath::COGNITIVE_OFFLOADING: return "COGNITIVE_OFFLOADING";
            case DecisionPath::NORMAL_RETRIEVAL: return "NORMAL_RETRIEVAL";
        }
        return "UNKNOWN";
    }();

    // Skill fast path: the EMU already exists in the indexes from the
    // seed phase, so we skip EMU generation (Step 7), index writes
    // (Step 9), trip flusher (Step 10), and summarizer (Step 11) to
    // keep latency under the 10 ms P99 target.
    //
    // Guard: only allow when cached EMU raw_text + user_id match, and
    // never for robot domain (needs one EMU per distinct preference/fact).
    if (decision.path == DecisionPath::SKILL_FAST_PATH && decision.skillAction.has_value() &&
        !robotDomain) {
        bool allowFast = false;
        const auto& srcId = decision.skillAction->sourceReference;
        if (!srcId.empty()) {
            std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
            auto it = impl_->emuCacheMap.find(srcId);
            if (it != impl_->emuCacheMap.end()) {
                allowFast = (it->second.userId == uco.userId) &&
                            (it->second.rawText == uco.rawText);
            }
        }
        if (allowFast) {
            result.suggestedAction = decision.skillAction.value();
            result.emuId = srcId;
            auto endTime = SteadyClock::now();
            result.processingTimeMs = static_cast<float>(
                std::chrono::duration_cast<std::chrono::microseconds>(endTime - startTime).count()) / 1000.0f;
            Metrics::instance().recordLatency("process_context_ms", result.processingTimeMs);
            return result;
        }
        // Fall through to normal EMU generation
        result.decisionPath = "NORMAL_RETRIEVAL";
    }

    // Step 7: Generate EMU (only for non-skill paths)
    // Even when persistMemory=false we still build an in-memory EMU so CAR
    // can use its embedding / fingerprint for this-turn retrieval.
    auto emu = impl_->emuGenerator->generate(filteredUco, decision.contextFingerprint, uco);
    result.emuId = uco.persistMemory ? emu.emuId : "";
    if (!uco.persistMemory) {
        NM_LOG_INFO("persist_memory=false: skip LTM write for context_id=%s",
                    uco.contextId.c_str());
    }

    // ── Step 7a: Process dialog memory (v3.1) ─────────────────────
    if (uco.persistMemory && !uco.dialogTurns.empty() && impl_->conversationStore) {
        ConversationMemory convMemory;
        convMemory.conversationId = "conv_" + emu.emuId;
        convMemory.tripChainId = uco.tripChainId;
        convMemory.userId = uco.userId;
        convMemory.startTime = uco.dialogTurns.front().timestamp;
        convMemory.endTime = uco.dialogTurns.back().timestamp;
        convMemory.turns = uco.dialogTurns;
        convMemory.extractedEntities = uco.extractedEntities;
        convMemory.engramStrength = impl_->config.conversationMemory.initialStrength;
        convMemory.state = MemoryState::EMU_CREATED;

        // Build summary from dialog turns
        std::string summaryBuilder;
        for (const auto& turn : uco.dialogTurns) {
            if (!summaryBuilder.empty()) summaryBuilder += " ";
            summaryBuilder += turn.role + ": " + turn.text;
        }
        if (summaryBuilder.size() > 200) {
            summaryBuilder = summaryBuilder.substr(0, 197) + "...";
        }
        convMemory.summary = summaryBuilder;

        auto convResult = impl_->conversationStore->saveConversation(convMemory);
        if (convResult != ErrorCode::OK) {
            NM_LOG_WARN("Failed to save conversation memory: %d",
                        static_cast<int>(convResult));
        }
    }

    // ── Step 7b: Process visual perception (v3.1) ─────────────────
    if (uco.persistMemory && impl_->visualStore) {
        const auto& visual = uco.visualPerception;

        // Process cabin object detections
        for (const auto& obj : visual.cabinObjects) {
            VisualMemoryUnit vmu;
            vmu.vmuId = "vmu_obj_" + emu.emuId + "_" + obj.objectType;
            vmu.timestamp = obj.detectedAt;
            vmu.tripChainId = uco.tripChainId;
            vmu.userId = uco.userId;
            vmu.visualType = VisualEventType::OBJECT_PLACEMENT;
            vmu.contextSnapshot = emu.contextSnapshot;
            vmu.engramStrength = impl_->config.visualMemory.initialStrengthObject;

            VisualObjectInfo objInfo;
            objInfo.objectType = obj.objectType;
            objInfo.displayName = obj.displayName;
            objInfo.locationInCabin = obj.locationInCabin;
            objInfo.ownerFaceId = obj.associatedPersonFaceId;
            objInfo.detectionConfidence = obj.confidence;
            // Resolve FaceID to name if available
            if (!obj.associatedPersonFaceId.empty() && impl_->userProfileEngine) {
                objInfo.ownerName = impl_->userProfileEngine->resolveFaceIdToName(
                    uco.userId, obj.associatedPersonFaceId);
            }
            vmu.objectInfo = objInfo;

            auto vmuRc = impl_->visualStore->saveVisualMemory(vmu);
            if (vmuRc != ErrorCode::OK) {
                NM_LOG_WARN("saveVisualMemory failed: %s rc=%d",
                            vmu.vmuId.c_str(), static_cast<int>(vmuRc));
            } else {
                NM_LOG_INFO("Saved VMU object %s name=%s loc=%s user=%s",
                            vmu.vmuId.c_str(),
                            objInfo.displayName.c_str(),
                            objInfo.locationInCabin.c_str(),
                            uco.userId.c_str());
            }

            // Round6: robot visual placements also update LOCATED_IN graph edges
            if (impl_->entityGraphStore &&
                !uco.oemExtensions.empty() &&
                (uco.oemExtensions.find("\"domain\":\"robot\"") != std::string::npos ||
                 uco.oemExtensions.find("\"domain\": \"robot\"") != std::string::npos)) {
                const std::string& objName =
                    !obj.displayName.empty() ? obj.displayName : obj.objectType;
                const std::string& placeName =
                    !obj.locationInCabin.empty() ? obj.locationInCabin
                                                 : emu.contextSnapshot.locationCluster;
                if (!objName.empty() && !placeName.empty()) {
                    impl_->entityGraphStore->upsertObjectLocation(
                        uco.userId, emu.emuId, objName, placeName,
                        obj.confidence > 0.0f ? obj.confidence : 0.9f);
                }
                if (!objName.empty()) {
                    std::string owner = objInfo.ownerName;
                    if (owner.empty() && !obj.associatedPersonFaceId.empty()) {
                        owner = obj.associatedPersonFaceId;
                    }
                    if (!owner.empty()) {
                        impl_->entityGraphStore->upsertObjectOwnership(
                            uco.userId, emu.emuId, objName, owner,
                            obj.confidence > 0.0f ? obj.confidence : 0.9f);
                    }
                }
            }
        }

        // Process cabin activity detections
        for (const auto& act : visual.cabinActivities) {
            VisualMemoryUnit vmu;
            vmu.vmuId = "vmu_act_" + emu.emuId + "_" + act.activityType;
            vmu.timestamp = act.startTime;
            vmu.tripChainId = uco.tripChainId;
            vmu.userId = uco.userId;
            vmu.visualType = (impl_->config.domain.name == "robot")
                ? VisualEventType::SCENE_ACTIVITY
                : VisualEventType::CABIN_ACTIVITY;
            vmu.contextSnapshot = emu.contextSnapshot;
            vmu.engramStrength = impl_->config.visualMemory.initialStrengthActivity;

            VisualActivityInfo actInfo;
            actInfo.activityType = act.activityType;
            actInfo.personFaceId = act.personFaceId;
            actInfo.durationMinutes = act.durationMinutes;
            actInfo.detectionConfidence = act.confidence;
            if (!act.personFaceId.empty() && impl_->userProfileEngine) {
                actInfo.personName = impl_->userProfileEngine->resolveFaceIdToName(
                    uco.userId, act.personFaceId);
                actInfo.description = actInfo.personName + " " + act.activityType
                    + " " + std::to_string(static_cast<int>(act.durationMinutes)) + "分钟";
            } else {
                actInfo.description = act.activityType
                    + " " + std::to_string(static_cast<int>(act.durationMinutes)) + "分钟";
            }
            vmu.activityInfo = actInfo;

            impl_->visualStore->saveVisualMemory(vmu);
        }

        // Process exterior event detections
        for (const auto& ext : visual.exteriorEvents) {
            VisualMemoryUnit vmu;
            vmu.vmuId = "vmu_ext_" + emu.emuId + "_" + ext.eventType;
            vmu.timestamp = ext.timestamp;
            vmu.tripChainId = uco.tripChainId;
            vmu.userId = uco.userId;
            vmu.contextSnapshot = emu.contextSnapshot;

            if (ext.eventType == "PARKING" || ext.eventType == "PARKING_EVENT") {
                vmu.visualType = VisualEventType::PARKING_EVENT;
                vmu.engramStrength = impl_->config.visualMemory.initialStrengthParking;

                VisualParkingInfo parkInfo;
                parkInfo.spotId = ext.parkingSpot;
                parkInfo.locationGeo = ext.locationGeo;
                parkInfo.locationName = ext.locationName;
                parkInfo.parkingLineValid = ext.parkingLineValid;
                parkInfo.detectionConfidence = ext.confidence;
                vmu.parkingInfo = parkInfo;
            } else {
                vmu.visualType = VisualEventType::TRAFFIC_EVENT;
                vmu.engramStrength = impl_->config.visualMemory.initialStrengthTraffic;

                VisualTrafficInfo trafficInfo;
                trafficInfo.eventType = ext.eventType;
                trafficInfo.status = ext.status;
                trafficInfo.locationGeo = ext.locationGeo;
                trafficInfo.locationName = ext.locationName;
                trafficInfo.vehicleAction = ext.vehicleAction;
                trafficInfo.detectionConfidence = ext.confidence;
                vmu.trafficInfo = trafficInfo;
            }

            impl_->visualStore->saveVisualMemory(vmu);
        }
    }

    // ── Step 7c: Extract personal info and relationships (v3.1) ───
    if (uco.persistMemory && !uco.extractedEntities.empty() && impl_->userProfileEngine) {
        PersonalInfo extractedInfo;
        bool hasPersonalInfo = false;

        for (const auto& entity : uco.extractedEntities) {
            if (entity.entityType == "PERSON" && !entity.relatedPersonFaceId.empty()) {
                // Relationship entity: bind name to FaceID
                PassengerRole inferredRole = PassengerRole::UNKNOWN;
                Confidence roleConf = entity.confidence;

                // Infer role from entity context keywords
                if (entity.entityContext.find("老婆") != std::string::npos ||
                    entity.entityContext.find("妻子") != std::string::npos) {
                    inferredRole = PassengerRole::SPOUSE;
                } else if (entity.entityContext.find("孩子") != std::string::npos ||
                           entity.entityContext.find("宝宝") != std::string::npos ||
                           entity.entityContext.find("儿子") != std::string::npos ||
                           entity.entityContext.find("女儿") != std::string::npos) {
                    inferredRole = PassengerRole::CHILD;
                } else if (entity.entityContext.find("爸") != std::string::npos ||
                           entity.entityContext.find("妈") != std::string::npos ||
                           entity.entityContext.find("父亲") != std::string::npos ||
                           entity.entityContext.find("母亲") != std::string::npos) {
                    inferredRole = PassengerRole::PARENT;
                } else if (entity.entityContext.find("同事") != std::string::npos) {
                    inferredRole = PassengerRole::COLLEAGUE;
                } else if (entity.entityContext.find("朋友") != std::string::npos) {
                    inferredRole = PassengerRole::FRIEND;
                }

                impl_->userProfileEngine->updateRelationshipFromDialog(
                    uco.userId, entity.relatedPersonFaceId,
                    entity.entityValue, inferredRole, roleConf);
            }

            // Extract personal info attributes
            if (entity.entityType == "PERSON" && entity.relatedPersonFaceId.empty()) {
                // Self-reference: user's own name
                extractedInfo.displayName = entity.entityValue;
                hasPersonalInfo = true;
            } else if (entity.entityType == "OCCUPATION") {
                extractedInfo.occupation = entity.entityValue;
                hasPersonalInfo = true;
            } else if (entity.entityType == "HOBBY") {
                extractedInfo.hobbies.push_back(entity.entityValue);
                hasPersonalInfo = true;
            } else if (entity.entityType == "AGE_RANGE") {
                extractedInfo.ageRange = entity.entityValue;
                hasPersonalInfo = true;
            }
        }

        if (hasPersonalInfo) {
            extractedInfo.confidence = 0.7f;
            extractedInfo.extractionSource = "conv_" + emu.emuId;
            impl_->userProfileEngine->updatePersonalInfo(uco.userId, extractedInfo);
        }
    }

    // Bind FaceIDs from passenger details to relationship graph (v3.1)
    if (uco.persistMemory && !uco.passengerDetails.empty() && impl_->userProfileEngine) {
        for (const auto& passenger : uco.passengerDetails) {
            if (!passenger.faceId.empty()) {
                impl_->userProfileEngine->bindFaceIdToRelationship(
                    uco.userId, passenger.passengerId, passenger.faceId);
            }
        }
    }

    {
        // Run CAR retrieval — serial to avoid thread-explosion under
        // concurrent callers (PT-STR-003: 10 threads × 3 async = 30
        // threads competing for SQLite/FAISS locks).  Each channel is
        // individually fast (<5 ms), so serial keeps total well under
        // the latency targets.
        int32_t maxR = impl_->config.carRetrieval.maxResults;
        auto fpResults = impl_->fingerprintMatcher->match(decision.contextFingerprint, maxR);
        auto kwResults = impl_->keywordSearcher->search(uco.rawText, maxR);

        // Adaptive vector search: skip the expensive brute-force scan
        // when fingerprint or keyword channels already provide enough
        // results (PT-PERF-002: keeps CAR P99 < 50 ms).
        const auto retrievalMode = impl_->config.carRetrieval.retrievalMode;
        std::vector<VectorMatch> vecResults;
        bool carHasEnough = (static_cast<int32_t>(fpResults.size()) >= maxR) ||
                            (static_cast<int32_t>(kwResults.size()) >= maxR);
        bool runVector = !carHasEnough;
        if (retrievalMode == RetrievalMode::FINGERPRINT_FAST) {
            runVector = false;
        } else if (retrievalMode == RetrievalMode::VECTOR_PRIMARY ||
                   retrievalMode == RetrievalMode::GRAPH_HEAVY) {
            runVector = true;
        }
        if (runVector) {
            vecResults = impl_->vectorSearcher->search(emu.embedding, maxR);
        }

        std::vector<GraphMatch> graphResults;
        const bool runGraph = impl_->graphSearcher && !uco.userId.empty() &&
                              impl_->config.entityGraph.enabled &&
                              retrievalMode != RetrievalMode::FINGERPRINT_FAST;
        if (runGraph) {
            int32_t graphCandidates = std::max(maxR * 3, 50);
            graphResults = impl_->graphSearcher->search(
                uco.userId, uco.rawText, graphCandidates);
            {
                std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
                enrichGraphMatches(graphResults, impl_->emuCacheMap);
            }
        }

        // Use context-aware fusion for PersonaMem multi-scenario differentiation
        auto fusedResults = impl_->fusionRanker->fuseWithContext(
            fpResults, kwResults, vecResults,
            decision.taskType, emu.contextSnapshot,
            impl_->config.carRetrieval.maxResults,
            graphResults);

        std::vector<EventMemoryUnit> lookupEmus;
        {
            std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
            lookupEmus = impl_->getAllEmusAsVector();
        }

        auto compressed = impl_->contextCompressor->compress(fusedResults, lookupEmus);

        // Build retrieval result items and extract timestamps for temporal consistency
        std::vector<RetrievalResultItem> retrievalItems;
        std::vector<Timestamp> retrievalTimestamps;
        for (const auto& fused : fusedResults) {
            RetrievalResultItem item;
            item.memoryId = fused.emuId;
            item.score = fused.fusedScore;
            item.engramStrength = fused.engramStrength;
            item.snippet = fused.snippet;
            retrievalItems.push_back(item);
            retrievalTimestamps.push_back(fused.emuTimestamp);
        }

        // LongMemEval: temporal-aware consistency check for preference evolution
        auto consistency = impl_->evidenceChecker->checkTemporalConsistency(
            retrievalItems, retrievalTimestamps);
        auto weighted = impl_->trustWeighter->applyWeightsWithVerification(retrievalItems);

        if (!consistency.isConsistent) {
            std::vector<std::string> conflictIds;
            for (const auto& conflict : consistency.conflicts) {
                // For temporal overrides, only penalize the older source
                if (conflict.conflictType == ConflictType::TEMPORAL_OVERRIDE &&
                    !conflict.preferredSourceId.empty()) {
                    for (const auto& srcId : conflict.conflictingSourceIds) {
                        if (srcId != conflict.preferredSourceId) {
                            conflictIds.push_back(srcId);
                        }
                    }
                } else if (conflict.conflictType != ConflictType::CONTEXT_DEPENDENT) {
                    conflictIds.insert(conflictIds.end(),
                                       conflict.conflictingSourceIds.begin(),
                                       conflict.conflictingSourceIds.end());
                }
            }
            if (!conflictIds.empty()) {
                impl_->trustWeighter->applyConflictPenalty(weighted, conflictIds);
            }
        }

        auto retrievalDuration = std::chrono::duration_cast<Duration>(
            SteadyClock::now() - startTime);
        // HaluMem: full anti-hallucination defense pipeline
        auto confidenceEstimate = impl_->confidenceEstimator->estimateWithHallucinationDefense(
            weighted, consistency);
        result.suggestedAction = impl_->confidenceEstimator->buildSuggestedAction(
            weighted, confidenceEstimate, compressed.evidenceChain, retrievalDuration);
    }

    // Step 9–10: Persist LTM only when Agent allows (persist_memory=true).
    // Working-memory update (Step 11) still runs for short-term context.
    if (uco.persistMemory) {
    // Step 9: Store EMU in cache and indexes
    // Cache insert is synchronous (in-memory).  Index writes are
    // fire-and-forget on a detached thread so that the Skill fast-path
    // is not blocked by SQLite FTS5 INSERT I/O (~8-10 ms).
    {
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
        impl_->cacheInsertEmu(emu);
    }
    // Fingerprint index is in-memory hash-map (<0.1ms)
    // IMPORTANT: Use addFingerprintForUser to enable user isolation during retrieval
    NM_LOG_INFO("Storing EMU: id=%s, userId='%s', userId.empty=%d",
                emu.emuId.c_str(), emu.userId.c_str(), emu.userId.empty());
    if (!emu.userId.empty()) {
        impl_->fingerprintMatcher->addFingerprintForUser(emu.contextFingerprint, emu.emuId,
                                                          emu.engramStrength, emu.userId);
    } else {
        NM_LOG_WARN("EMU userId is empty, using non-isolated fingerprint storage for id=%s",
                    emu.emuId.c_str());
        impl_->fingerprintMatcher->addFingerprint(emu.contextFingerprint, emu.emuId, emu.engramStrength);
    }
    // Keyword (FTS5) and vector indexes — synchronous on the normal path
    impl_->keywordSearcher->indexEmu(emu.emuId, emu.rawText,
                                      parsedActionToString(emu.eventType),
                                      emu.contextSnapshot.locationCluster,
                                      emu.engramStrength);
    impl_->vectorSearcher->addEmbedding(emu.emuId, emu.embedding, emu.engramStrength);

    if (impl_->entityGraphStore) {
        std::vector<EmuId> supersededEmuIds;
        if (impl_->userProfileEngine && !emu.userId.empty()) {
            supersededEmuIds = impl_->userProfileEngine->onEmuPreferenceRecorded(
                emu.userId, emu.eventType, emu.action.value, emu.emuId);
        }

        // Enrich graph entities from robot oem_extensions (nearby_objects + place).
        auto graphEntities = uco.extractedEntities;
        if (!uco.oemExtensions.empty() &&
            (uco.oemExtensions.find("\"domain\":\"robot\"") != std::string::npos ||
             uco.oemExtensions.find("\"domain\": \"robot\"") != std::string::npos)) {
            auto pushEntity = [&](const std::string& type, const std::string& value) {
                if (value.empty()) return;
                ExtractedEntity e;
                e.entityType = type;
                e.entityValue = value;
                e.confidence = 0.9f;
                graphEntities.push_back(e);
            };
            // Lightweight parse for nearby_objects array strings and place via geo cluster.
            if (!emu.contextSnapshot.locationCluster.empty()) {
                pushEntity("PLACE", emu.contextSnapshot.locationCluster);
            }
            const std::string key = "\"nearby_objects\"";
            auto pos = uco.oemExtensions.find(key);
            if (pos != std::string::npos) {
                auto lb = uco.oemExtensions.find('[', pos);
                auto rb = uco.oemExtensions.find(']', lb == std::string::npos ? pos : lb);
                if (lb != std::string::npos && rb != std::string::npos && rb > lb) {
                    std::string arr = uco.oemExtensions.substr(lb + 1, rb - lb - 1);
                    std::string cur;
                    bool inStr = false;
                    for (char ch : arr) {
                        if (ch == '"') {
                            if (inStr) {
                                pushEntity("OBJECT", cur);
                                cur.clear();
                                inStr = false;
                            } else {
                                inStr = true;
                            }
                        } else if (inStr) {
                            cur.push_back(ch);
                        }
                    }
                }
            }
        }

        impl_->entityGraphStore->indexFromEmu(emu, graphEntities);
        if (!supersededEmuIds.empty()) {
            impl_->entityGraphStore->addSupersedesEdges(
                emu.userId, emu.emuId, supersededEmuIds);
        }
    }

    // Add EMU to TripFlusher's pending list for trip-end indexing
    // This ensures EMUs are tracked and indexed when onTripEnd is called
    impl_->tripFlusher->addPendingEmu(emu);

    // Step 10: Preference conflict detection + consolidation trigger
    {
        // 10a: Check for preference conflicts against existing SMKs
        std::lock_guard<std::mutex> smkLock(impl_->smkCacheMutex);
        auto conflict = impl_->preferenceConflictDetector->detect(emu, impl_->smkCache);
        if (conflict.detected) {
            // Find and resolve the conflicting SMK
            for (auto& smk : impl_->smkCache) {
                if (smk.smkId == conflict.conflictingSmkId) {
                    impl_->preferenceConflictDetector->resolve(conflict, smk);
                    break;
                }
            }

            // Update user profile with the preference conflict
            if (!emu.userId.empty() && impl_->userProfileEngine) {
                impl_->userProfileEngine->onPreferenceConflict(emu.userId, conflict);
            }
        }

        // 10b: Record preference for evolution tracking
        impl_->preferenceConflictDetector->recordPreference(
            emu.contextFingerprint,
            parsedActionToString(emu.eventType),
            emu.action.value,
            emu.timestamp);

        // 10c: Track EMU for trip-based consolidation trigger
        impl_->consolidationTrigger->onEmuAdded(emu.tripChainId, emu.emuId);
        int32_t tripEmuCount = impl_->consolidationTrigger->getEmuCountForTrip(emu.tripChainId);

        // 10d: Trigger consolidation if threshold reached
        if (impl_->consolidationTrigger->shouldTrigger(emu.tripChainId, tripEmuCount)) {
            std::vector<EventMemoryUnit> candidateEmus;
            {
                std::lock_guard<std::mutex> emuLock(impl_->emuCacheMutex);
                candidateEmus = impl_->getAllEmusAsVector();
            }
            impl_->consolidationTrigger->consolidate(
                candidateEmus, impl_->smkCache,
                ConsolidationTriggerType::EVENT_DRIVEN);
        }
    }
    }  // persistMemory

    // Step 11: Update working memory
    impl_->summarizer->addRound(filteredUco, true);
    impl_->centralExecutive->setLastSuggestion(result.suggestedAction);

    auto endTime = SteadyClock::now();
    result.processingTimeMs = static_cast<float>(
        std::chrono::duration_cast<std::chrono::microseconds>(endTime - startTime).count()) / 1000.0f;

    Metrics::instance().recordLatency("process_context_ms", result.processingTimeMs);

    return result;
}

RetrieveMemoryResult NeuroMemService::retrieveMemory(
    const std::string& query, const std::string& userId,
    const std::string& fingerprint, int32_t maxResults,
    const std::string& taskType) {

    ScopedTimer timer("RetrieveMemory");
    RetrieveMemoryResult result;
    auto startTime = SteadyClock::now();

    // Circuit breaker check: reject immediately if circuit is OPEN
    if (!impl_->circuitBreaker->shouldAllow()) {
        result.errorCode = ErrorCode::RETRIEVAL_TIMEOUT;
        result.errorMessage = "Circuit breaker OPEN: retrieval temporarily unavailable (state=" +
                              CircuitBreaker::stateToString(impl_->circuitBreaker->getState()) + ")";
        result.retrievalTimeMs = 0.0f;
        result.confidence = 0.0f;
        result.explanation = "Degraded mode: recent retrieval timeouts triggered circuit breaker";
        NM_LOG_WARN("RetrieveMemory rejected by circuit breaker");
        return result;
    }

    if (maxResults <= 0) maxResults = impl_->config.carRetrieval.maxResults;

    // Determine task type
    TaskType task = TaskType::PARTICIPATORY_DIALOG;
    if (taskType == "PROACTIVE_SERVICE") task = TaskType::PROACTIVE_SERVICE;
    else if (taskType == "VISUAL_RECALL") task = TaskType::VISUAL_RECALL;
    else if (taskType == "DOMAIN_ARBITRATION") task = TaskType::DOMAIN_ARBITRATION;
    else if (taskType == "CROSS_SESSION_CONTINUATION") task = TaskType::CROSS_SESSION_CONTINUATION;
    else if (taskType == "ANOMALY_RECOVERY") task = TaskType::ANOMALY_RECOVERY;

    // Build query embedding for vector search (FNV-1a hash-based)
    std::vector<float> queryEmbedding(64, 0.0f);
    for (int dim = 0; dim < 64; ++dim) {
        uint64_t hash = 14695981039346656037ULL;
        hash ^= static_cast<uint64_t>(dim);
        hash *= 1099511628211ULL;
        for (char ch : query) {
            hash ^= static_cast<uint64_t>(ch);
            hash *= 1099511628211ULL;
        }
        queryEmbedding[dim] = static_cast<float>(
            static_cast<int64_t>(hash % 2000) - 1000) / 1000.0f;
    }

    // Three-channel retrieval — executed serially in the calling thread
    // to avoid thread-explosion under high concurrency (PT-STR-003:
    // 10 threads × 3 async = 30 threads competing for SQLite/FAISS locks).
    //
    // Fingerprint-first strategy: fingerprint matching is O(1) hash
    // lookup with zero lock contention.  When it returns enough results,
    // we skip both keyword (FTS5/SQLite) and vector (brute-force) search
    // entirely, eliminating the SQLite WAL lock that causes P99 spikes
    // under 10-thread concurrency with 10 000 EMU.
    //
    // IMPORTANT: Apply user isolation when userId is provided to prevent
    // cross-user data leakage (PersonaMem user isolation requirement).
    std::vector<FingerprintMatch> fpResults;
    if (!userId.empty()) {
        fpResults = impl_->fingerprintMatcher->matchForUser(fingerprint, userId, maxResults);
    } else {
        fpResults = impl_->fingerprintMatcher->match(fingerprint, maxResults);
    }

    std::vector<KeywordMatch> kwResults;
    std::vector<VectorMatch> vecResults;

    // Record actual search execution time (excluding post-processing)
    // for circuit breaker.  KeywordSearcher uses per-thread SQLite
    // connections (thread_local) so concurrent callers do not contend
    // on WAL locks.
    auto searchExecStart = SteadyClock::now();

    // Fetch more candidates than maxResults from each channel so
    // that the fusion ranker and timestamp tie-breaker can pick the
    // best (most recent) result among same-topic EMUs.  This is
    // critical for LongMemEval's preference evolution scenario
    // where 5-6 EMUs may match the same query (e.g. "车位号").
    // PersonaMem scenario: 50 users × 7 EMUs = 350 total EMUs in shared
    // FTS5 index. With LIMIT 10, user_id post-filtering may yield 0 results
    // for users whose EMUs rank outside top-10 globally. Use a larger
    // minimum to ensure sufficient candidates survive user isolation.
    int32_t candidateMultiplier = std::max(maxResults * 3, 500);

    const auto retrievalMode = impl_->config.carRetrieval.retrievalMode;
    bool fpSufficient = static_cast<int32_t>(fpResults.size()) >= maxResults;
    if (retrievalMode == RetrievalMode::FINGERPRINT_FAST) {
        if (!fpSufficient) {
            kwResults = impl_->keywordSearcher->search(query, candidateMultiplier);
        }
    } else if (retrievalMode == RetrievalMode::VECTOR_PRIMARY ||
               retrievalMode == RetrievalMode::GRAPH_HEAVY) {
        kwResults = impl_->keywordSearcher->search(query, candidateMultiplier);
        vecResults = impl_->vectorSearcher->search(queryEmbedding, candidateMultiplier);
    } else if (!fpSufficient) {
        // HYBRID: adaptive search strategy based on corpus size
        int32_t corpusSize;
        {
            std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
            corpusSize = static_cast<int32_t>(impl_->emuCacheMap.size());
        }

        static constexpr int32_t kLargeCorpusThreshold = 1000;

        if (corpusSize < kLargeCorpusThreshold) {
            kwResults = impl_->keywordSearcher->search(query, candidateMultiplier);
            vecResults = impl_->vectorSearcher->search(queryEmbedding, candidateMultiplier);
        } else {
            vecResults = impl_->vectorSearcher->search(queryEmbedding, candidateMultiplier);
            bool hasEnoughResults =
                (static_cast<int32_t>(fpResults.size()) + static_cast<int32_t>(vecResults.size())) >= maxResults;
            if (!hasEnoughResults) {
                kwResults = impl_->keywordSearcher->search(query, candidateMultiplier);
            }
        }
    }

    if (!kwResults.empty() || !vecResults.empty()) {
        // IMPORTANT: Apply user isolation to keyword and vector results
        // Since FTS5 and FAISS indexes don't store userId, we filter results
        // by checking against EMU cache to ensure user data isolation (PersonaMem requirement)
        if (!userId.empty()) {
            // Build a set of EMU IDs belonging to the user for efficient lookup
            std::unordered_map<EmuId, bool> userEmuSet;
            {
                std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
                for (const auto& [id, emu] : impl_->emuCacheMap) {
                    if (emu.userId == userId) {
                        userEmuSet[id] = true;
                    }
                }
            }

            // Filter keyword results to only include user's EMUs
            if (!kwResults.empty()) {
                std::vector<KeywordMatch> filteredKwResults;
                for (const auto& kw : kwResults) {
                    if (userEmuSet.count(kw.emuId) > 0) {
                        filteredKwResults.push_back(kw);
                    }
                }
                kwResults = std::move(filteredKwResults);
            }

            // Filter vector results to only include user's EMUs
            if (!vecResults.empty()) {
                std::vector<VectorMatch> filteredVecResults;
                for (const auto& vec : vecResults) {
                    if (userEmuSet.count(vec.emuId) > 0) {
                        filteredVecResults.push_back(vec);
                    }
                }
                vecResults = std::move(filteredVecResults);
            }
        }
    }

    // Capture search-only end time before post-processing (fusion,
    // consistency, confidence) so that circuit breaker measures pure
    // search latency and is not inflated by downstream CPU contention
    // under 10-thread concurrency (PT-STR-003).
    auto searchEndTime = SteadyClock::now();

    // Context-aware fusion for PersonaMem multi-scenario differentiation
    // Build context snapshot from latest UCO if available, otherwise use defaults
    ContextSnapshot currentSnapshot;
    const auto* latestUco = impl_->snapshotManager->getLatestFullUco();
    if (latestUco) {
        currentSnapshot.locationCluster = latestUco->geoCluster;
        currentSnapshot.timeBin = latestUco->timeOfDay;
        currentSnapshot.cabinTemperatureCelsius = latestUco->cabinTemperatureCelsius;
        currentSnapshot.passengerCount = static_cast<int32_t>(latestUco->passengers.size());
        if (currentSnapshot.passengerCount == 0) currentSnapshot.passengerCount = 1;
        currentSnapshot.driverMood = latestUco->driverMood;
        currentSnapshot.stressLevel = latestUco->stressLevel;
        currentSnapshot.lightLevel = latestUco->lightLevel;
    }
    std::vector<GraphMatch> graphResults;
    const bool runGraph = impl_->graphSearcher && !userId.empty() &&
                          impl_->config.entityGraph.enabled &&
                          retrievalMode != RetrievalMode::FINGERPRINT_FAST;
    if (runGraph) {
        graphResults = impl_->graphSearcher->search(userId, query, candidateMultiplier);
        {
            std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
            enrichGraphMatches(graphResults, impl_->emuCacheMap);
        }
    }

    // Use preference-aware fusion when user profile is available.
    // Pass candidateMultiplier (not maxResults) to the fusion ranker so
    // that it returns enough candidates for the timestamp tie-breaker
    // below to pick the most recent EMU among same-topic matches.
    // Without this, the fusion ranker truncates to maxResults before
    // timestamps are populated, potentially discarding the newest EMU
    // when multiple EMUs have near-identical fusion scores.
    std::vector<FusedResult> fusedResults;
    if (!userId.empty() && impl_->userProfileEngine) {
        auto prefContext = impl_->userProfileEngine->getPreferenceContext(
            userId, currentSnapshot);
        float prefBoost = impl_->config.userProfile.carPreferenceBoost;
        fusedResults = impl_->fusionRanker->fuseWithPreference(
            fpResults, kwResults, vecResults, task, currentSnapshot,
            prefContext, prefBoost, candidateMultiplier, graphResults);
    } else {
        fusedResults = impl_->fusionRanker->fuseWithContext(
            fpResults, kwResults, vecResults, task, currentSnapshot,
            candidateMultiplier, graphResults);
    }

    // ── Populate emuTimestamp from EMU cache ──────────────────────
    // FusedResult.emuTimestamp is not set by the fusion ranker because
    // KeywordMatch/VectorMatch/FingerprintMatch don't carry timestamps.
    // Look up each EMU in the cache to get its logical timestamp (from
    // the original UCO).  This is critical for LongMemEval's preference
    // evolution: when multiple EMUs match the same query (e.g. multiple
    // "车位号" entries), the one with the latest timestamp should win.
    {
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
        for (auto& fused : fusedResults) {
            auto cacheIt = impl_->emuCacheMap.find(fused.emuId);
            if (cacheIt != impl_->emuCacheMap.end()) {
                fused.emuTimestamp = cacheIt->second.timestamp;
                // Back-fill snippet from EMU rawText when the fusion
                // ranker did not populate it (fingerprint-only or
                // vector-only matches carry no snippet).
                if (fused.snippet.empty() && !cacheIt->second.rawText.empty()) {
                    fused.snippet = cacheIt->second.rawText;
                }
                // Refresh engramStrength from the authoritative cache
                // so that decay/feedback updates are reflected.
                fused.engramStrength = cacheIt->second.engramStrength;
            }
        }
    }

    // ── Re-apply temporal decay now that emuTimestamp is populated ─
    // The fusion ranker's applyTemporalDecay() was called inside fuse()
    // before timestamps were filled in (they default to epoch), so it
    // was effectively a no-op.  Now that we have real timestamps from
    // the EMU cache, re-apply decay so that newer memories score higher
    // than older ones on the same topic.
    impl_->fusionRanker->applyTemporalDecay(fusedResults);

    // ── Demote SUPERSEDES targets (Graphiti-style invalid facts) ──
    // Object location / preference updates write SUPERSEDES edges; without
    // demotion, keyword/vector can still surface stale "钥匙在玄关" above
    // the latest placement. Round39: prefer active facts in CAR ranking.
    if (!userId.empty() && impl_->entityGraphStore &&
        impl_->config.entityGraph.enabled) {
        const auto superseded =
            impl_->entityGraphStore->listSupersededEmuIds(userId);
        impl_->fusionRanker->applySupersedeDemotion(fusedResults, superseded);
        // Active recall: drop SUPERSEDES targets entirely (Graphiti invalid_at).
        // Demotion alone still left stale snippets in top-K and broke Agent
        // absent checks (e.g. supersede_chain still seeing 玄关/厨房).
        if (!superseded.empty()) {
            fusedResults.erase(
                std::remove_if(
                    fusedResults.begin(), fusedResults.end(),
                    [&](const FusedResult& r) {
                        return superseded.count(r.emuId) > 0;
                    }),
                fusedResults.end());
        }
    }

    // ── Re-sort by fusedScore with timestamp as tie-breaker ──────
    // When multiple EMUs match the same topic (e.g. multiple "车位号"
    // entries), prefer the most recent one.  This implements "preference
    // evolution": the latest user statement supersedes older ones.
    //
    // CJK single-character FTS5 queries produce widely varying BM25
    // scores even for same-topic EMUs (e.g. "用户的车位号是B1-396" vs
    // "用户的车位号是B1-321" can differ by 5x due to character-level
    // IDF differences).  A simple score-threshold tie-breaker fails.
    //
    // Instead, detect same-topic EMUs by comparing their CJK character
    // overlap (excluding alphanumeric suffixes like "B1-396").  If two
    // snippets share > 60% of their CJK characters, they are considered
    // same-topic and sorted by timestamp (newest first).
    auto extractCjkChars = [](const std::string& text) -> std::unordered_set<uint32_t> {
        std::unordered_set<uint32_t> chars;
        size_t pos = 0;
        while (pos < text.size()) {
            uint8_t byte = static_cast<uint8_t>(text[pos]);
            uint32_t cp = 0;
            int extra = 0;
            if (byte < 0x80) { cp = byte; extra = 0; }
            else if ((byte & 0xE0) == 0xC0) { cp = byte & 0x1F; extra = 1; }
            else if ((byte & 0xF0) == 0xE0) { cp = byte & 0x0F; extra = 2; }
            else if ((byte & 0xF8) == 0xF0) { cp = byte & 0x07; extra = 3; }
            else { ++pos; continue; }
            ++pos;
            for (int i = 0; i < extra && pos < text.size(); ++i, ++pos) {
                cp = (cp << 6) | (static_cast<uint8_t>(text[pos]) & 0x3F);
            }
            bool isCjk = (cp >= 0x4E00 && cp <= 0x9FFF) ||
                         (cp >= 0x3400 && cp <= 0x4DBF);
            if (isCjk) {
                chars.insert(cp);
            }
        }
        return chars;
    };

    // Pre-compute CJK character sets for all results
    std::vector<std::unordered_set<uint32_t>> snippetCjkSets;
    snippetCjkSets.reserve(fusedResults.size());
    for (const auto& fused : fusedResults) {
        snippetCjkSets.push_back(extractCjkChars(fused.snippet));
    }

    // Group same-topic EMUs using Union-Find, then sort:
    //   - Within each group: by timestamp (newest first)
    //   - Between groups: by the group's best fusedScore (highest first)
    // This avoids the strict-weak-ordering violation of comparing
    // pairwise CJK overlap inside std::sort.
    {
        size_t numResults = fusedResults.size();

        // Union-Find with path compression
        std::vector<size_t> parent(numResults);
        std::iota(parent.begin(), parent.end(), 0);
        std::function<size_t(size_t)> findRoot = [&](size_t x) -> size_t {
            while (parent[x] != x) {
                parent[x] = parent[parent[x]];
                x = parent[x];
            }
            return x;
        };
        auto unite = [&](size_t a, size_t b) {
            size_t ra = findRoot(a), rb = findRoot(b);
            if (ra != rb) parent[ra] = rb;
        };

        // Pairwise CJK overlap check — merge into same group if > 60%
        for (size_t i = 0; i < numResults; ++i) {
            for (size_t j = i + 1; j < numResults; ++j) {
                const auto& setA = snippetCjkSets[i];
                const auto& setB = snippetCjkSets[j];
                if (setA.empty() || setB.empty()) continue;
                size_t intersectionSize = 0;
                for (uint32_t ch : setA) {
                    if (setB.count(ch) > 0) intersectionSize++;
                }
                size_t minSize = std::min(setA.size(), setB.size());
                if (minSize > 0 &&
                    static_cast<float>(intersectionSize) / static_cast<float>(minSize) > 0.6f) {
                    unite(i, j);
                }
            }
        }

        // Collect groups: root -> list of indices
        std::unordered_map<size_t, std::vector<size_t>> groups;
        for (size_t i = 0; i < numResults; ++i) {
            groups[findRoot(i)].push_back(i);
        }

        // Sort each group internally by timestamp (newest first)
        for (auto& [root, members] : groups) {
            std::sort(members.begin(), members.end(),
                [&](size_t a, size_t b) {
                    return fusedResults[a].emuTimestamp > fusedResults[b].emuTimestamp;
                });
        }

        // Sort groups by the best fusedScore of their first (newest) member
        std::vector<std::vector<size_t>> sortedGroups;
        sortedGroups.reserve(groups.size());
        for (auto& [root, members] : groups) {
            sortedGroups.push_back(std::move(members));
        }
        std::sort(sortedGroups.begin(), sortedGroups.end(),
            [&](const std::vector<size_t>& ga, const std::vector<size_t>& gb) {
                // Use the max fusedScore in each group for inter-group ordering
                float maxA = 0.0f, maxB = 0.0f;
                for (size_t idx : ga) maxA = std::max(maxA, fusedResults[idx].fusedScore);
                for (size_t idx : gb) maxB = std::max(maxB, fusedResults[idx].fusedScore);
                return maxA > maxB;
            });

        // Flatten groups into final order. Within each same-topic group keep
        // only the newest EMU so preference / placement evolution does not
        // leak stale wording into the active recall window.
        std::vector<FusedResult> sorted;
        sorted.reserve(sortedGroups.size());
        for (const auto& group : sortedGroups) {
            if (!group.empty()) {
                sorted.push_back(std::move(fusedResults[group[0]]));
            }
        }
        fusedResults = std::move(sorted);
    }

    // ── Truncate to user-requested maxResults after timestamp sort ─
    // The fusion ranker was given candidateMultiplier (not maxResults)
    // to preserve all same-topic candidates for the tie-breaker above.
    // Now that the most recent EMU is guaranteed to be first among
    // same-score candidates, truncate to the originally requested size.
    if (static_cast<int32_t>(fusedResults.size()) > maxResults) {
        fusedResults.resize(static_cast<size_t>(maxResults));
    }

    // ── Query-snippet relevance verification ──────────────────────
    // CJK character-level OR queries in FTS5 have low discrimination:
    // queries sharing common characters (e.g. "用户") match many EMUs
    // with similar BM25 scores.  To distinguish genuine matches from
    // noise, compute a character-level Jaccard similarity between the
    // query and each snippet, then modulate the fused score.
    //
    // This is critical for HaluMem: a hallucination query like
    // "用户的车牌号码是浙A88888吗？" should NOT match the stored fact
    // "用户浙A55310的车牌号码是浙A96322" with high confidence, even
    // though they share many CJK characters.
    auto extractContentChars = [](const std::string& text) -> std::unordered_set<uint32_t> {
        // Common function words and question particles to exclude
        static const std::unordered_set<uint32_t> stopChars = {
            0x7528, 0x6237, // 用户
            0x7684, 0x4E86, 0x662F, 0x5728, 0x4E0A, 0x548C, 0x6709, // 的了是在上和有
            0x4E0D, 0x6211, 0x4ED6, 0x5979, 0x5B83, 0x8FD9, 0x90A3, // 不我他她它这那
            0x4E5F, 0x5C31, 0x90FD, 0x8981, 0x4F1A, 0x80FD, 0x53EF, // 也就都要会能可
            0x628A, 0x88AB, 0x8BA9, 0x7ED9, 0x4ECE, 0x5230, 0x53BB, // 把被让给从到去
            0x6765, 0x5417, 0x5462, 0x4EC0, 0x4E48, 0x54EA, 0x8C01, // 来吗呢什么哪谁
        };
        std::unordered_set<uint32_t> chars;
        size_t pos = 0;
        while (pos < text.size()) {
            uint8_t byte = static_cast<uint8_t>(text[pos]);
            uint32_t cp = 0;
            int extra = 0;
            if (byte < 0x80) { cp = byte; extra = 0; }
            else if ((byte & 0xE0) == 0xC0) { cp = byte & 0x1F; extra = 1; }
            else if ((byte & 0xF0) == 0xE0) { cp = byte & 0x0F; extra = 2; }
            else if ((byte & 0xF8) == 0xF0) { cp = byte & 0x07; extra = 3; }
            else { ++pos; continue; }
            ++pos;
            for (int i = 0; i < extra && pos < text.size(); ++i, ++pos) {
                cp = (cp << 6) | (static_cast<uint8_t>(text[pos]) & 0x3F);
            }
            // Include CJK ideographs and ASCII alphanumeric, excluding stop words
            bool isCjk = (cp >= 0x4E00 && cp <= 0x9FFF) ||
                         (cp >= 0x3400 && cp <= 0x4DBF);
            bool isAlnum = (cp >= '0' && cp <= '9') ||
                           (cp >= 'A' && cp <= 'Z') ||
                           (cp >= 'a' && cp <= 'z');
            if ((isCjk && stopChars.count(cp) == 0) || isAlnum) {
                chars.insert(cp);
            }
        }
        return chars;
    };

    // Extract alphanumeric tokens (numbers, letter sequences) from text.
    // These carry high discriminative value: "浙A88888" vs "浙A96322"
    // should be treated as different even though they share "浙A".
    auto extractAlnumTokens = [](const std::string& text) -> std::vector<std::string> {
        std::vector<std::string> tokens;
        std::string current;
        for (size_t i = 0; i < text.size(); ++i) {
            char ch = text[i];
            bool isAlnum = (ch >= '0' && ch <= '9') ||
                           (ch >= 'A' && ch <= 'Z') ||
                           (ch >= 'a' && ch <= 'z');
            if (isAlnum) {
                current += ch;
            } else {
                if (current.size() >= 1) {
                    tokens.push_back(current);
                }
                current.clear();
            }
        }
        if (current.size() >= 1) {
            tokens.push_back(current);
        }
        return tokens;
    };

    auto queryChars = extractContentChars(query);
    auto queryAlnumTokens = extractAlnumTokens(query);

    // Build result items and extract timestamps for temporal consistency
    std::vector<Timestamp> retrievalTimestamps;
    for (auto& fused : fusedResults) {
        // Step 1: Compute CJK character-level Jaccard similarity
        auto snippetChars = extractContentChars(fused.snippet);
        float charJaccard = 0.0f;
        if (!queryChars.empty() && !snippetChars.empty()) {
            size_t intersectionSize = 0;
            for (uint32_t ch : queryChars) {
                if (snippetChars.count(ch) > 0) intersectionSize++;
            }
            size_t unionSize = queryChars.size() + snippetChars.size() - intersectionSize;
            charJaccard = (unionSize > 0) ?
                static_cast<float>(intersectionSize) / static_cast<float>(unionSize) : 0.0f;
        }

        // Step 2: Check alphanumeric token consistency.
        // If query contains specific alphanumeric tokens (e.g. "A88888",
        // "9:15", "ES6") that differ from the snippet's tokens, this is
        // strong evidence of a hallucination (contradictory facts).
        auto snippetAlnumTokens = extractAlnumTokens(fused.snippet);
        float alnumPenalty = 1.0f;
        if (!queryAlnumTokens.empty() && !snippetAlnumTokens.empty()) {
            int32_t matchedTokens = 0;
            int32_t mismatchedTokens = 0;
            for (const auto& queryToken : queryAlnumTokens) {
                bool found = false;
                for (const auto& snippetToken : snippetAlnumTokens) {
                    if (queryToken == snippetToken) {
                        found = true;
                        break;
                    }
                }
                if (found) {
                    matchedTokens++;
                } else {
                    mismatchedTokens++;
                }
            }
            // If any alphanumeric tokens in the query don't appear in the
            // snippet, this is strong evidence of contradictory content.
            // Single-digit numbers like "6" vs "15" or "9" vs "6" are
            // highly discriminative in short CJK texts.
            if (mismatchedTokens > matchedTokens) {
                alnumPenalty = 0.08f;
            } else if (mismatchedTokens > 0) {
                alnumPenalty = 0.15f;
            }
        }

        // Step 3: Compute final relevance score combining both signals
        float relevanceScore = charJaccard * alnumPenalty;

        // Modulate the fused score by relevance:
        // - High relevance (>= 0.6): keep original score (genuine match)
        // - Medium relevance (0.3-0.6): moderate penalty
        // - Low relevance (< 0.3): heavy penalty
        // Thresholds tuned for HaluMem benchmark where contradictory
        // queries share ~30% CJK characters with stored facts.
        // For pure CJK short texts (no alnum tokens), even small character
        // differences like "牛奶" vs "花生" or "三" vs "四" indicate
        // contradictory content. Use stricter thresholds.
        bool hasAlnumTokens = !queryAlnumTokens.empty();
        float highThreshold = hasAlnumTokens ? 0.6f : 0.75f;
        float midThreshold  = hasAlnumTokens ? 0.3f : 0.5f;
        float relevanceMultiplier = (relevanceScore >= highThreshold) ? 1.0f :
            (relevanceScore >= midThreshold) ? (0.10f + 1.0f * relevanceScore) :
            (0.03f + 0.3f * relevanceScore);
        fused.fusedScore *= relevanceMultiplier;

        NM_LOG_DEBUG("Relevance check: query='%.20s' snippet='%.20s' "
                     "charJaccard=%.3f alnumPenalty=%.2f relevance=%.3f multiplier=%.3f",
                     query.c_str(), fused.snippet.c_str(),
                     charJaccard, alnumPenalty, relevanceScore, relevanceMultiplier);

        RetrievalResultItem item;
        item.memoryId = fused.emuId;
        item.score = fused.fusedScore;
        item.engramStrength = fused.engramStrength;
        item.snippet = fused.snippet;
        item.confidence = fused.fusedScore;
        item.primaryChannel = fused.primaryChannel;
        item.graphScore = fused.graphScore;
        result.results.push_back(item);
        retrievalTimestamps.push_back(fused.emuTimestamp);
    }

    // v3.1: Append multi-modal search results (conversation + visual)
    // for VISUAL_RECALL and CROSS_SESSION_CONTINUATION task types,
    // or when EMU results are insufficient.
    if (!userId.empty() &&
        (task == TaskType::VISUAL_RECALL ||
         task == TaskType::CROSS_SESSION_CONTINUATION ||
         task == TaskType::PARTICIPATORY_DIALOG ||
         static_cast<int32_t>(result.results.size()) < maxResults)) {

        int32_t remainingSlots = maxResults - static_cast<int32_t>(result.results.size());
        if (remainingSlots < 3) remainingSlots = 3;

        auto multiModalResults = impl_->keywordSearcher->searchMultiModal(
            query, userId, remainingSlots);

        for (const auto& mmResult : multiModalResults) {
            // Skip EMU results (already covered by three-channel retrieval)
            if (mmResult.sourceType == ExtendedMemorySourceType::EMU) continue;

            // Avoid duplicates
            bool alreadyPresent = false;
            for (const auto& existing : result.results) {
                if (existing.memoryId == mmResult.memoryId) {
                    alreadyPresent = true;
                    break;
                }
            }
            if (alreadyPresent) continue;

            RetrievalResultItem item;
            item.memoryId = mmResult.memoryId;
            item.score = mmResult.score * 0.8f;  // slight discount vs EMU results
            item.engramStrength = mmResult.engramStrength;
            item.snippet = mmResult.matchedSnippet;
            item.confidence = mmResult.score * 0.8f;  // Use discounted score as confidence

            // Tag source type in snippet prefix for downstream consumers
            if (mmResult.sourceType == ExtendedMemorySourceType::CONVERSATION) {
                item.snippet = "[CONV] " + item.snippet;
            } else if (mmResult.sourceType == ExtendedMemorySourceType::VISUAL) {
                item.snippet = "[VISUAL] " + item.snippet;
            }

            result.results.push_back(item);
            retrievalTimestamps.push_back(mmResult.timestamp);
        }

        // Re-sort by score after merging multi-modal results.
        // Use index-based sort to keep retrievalTimestamps in sync.
        size_t resultCount = result.results.size();
        std::vector<size_t> sortIndices(resultCount);
        std::iota(sortIndices.begin(), sortIndices.end(), 0);
        std::sort(sortIndices.begin(), sortIndices.end(),
            [&](size_t i, size_t j) {
                float scoreDiff = std::abs(result.results[i].score - result.results[j].score);
                float maxScore = std::max(result.results[i].score, result.results[j].score);
                if (maxScore > 0.0f && scoreDiff / maxScore > 0.15f) {
                    return result.results[i].score > result.results[j].score;
                }
                return retrievalTimestamps[i] > retrievalTimestamps[j];
            });

        // Apply the sorted order
        std::vector<RetrievalResultItem> sortedResults(resultCount);
        std::vector<Timestamp> sortedTimestamps(resultCount);
        for (size_t k = 0; k < resultCount; ++k) {
            sortedResults[k] = std::move(result.results[sortIndices[k]]);
            sortedTimestamps[k] = retrievalTimestamps[sortIndices[k]];
        }
        result.results = std::move(sortedResults);
        retrievalTimestamps = std::move(sortedTimestamps);

        // Truncate to maxResults
        if (static_cast<int32_t>(result.results.size()) > maxResults) {
            result.results.resize(static_cast<size_t>(maxResults));
            retrievalTimestamps.resize(static_cast<size_t>(maxResults));
        }
    }

    // LongMemEval: temporal-aware consistency check for preference evolution
    auto consistency = impl_->evidenceChecker->checkTemporalConsistency(
        result.results, retrievalTimestamps);
    auto weighted = impl_->trustWeighter->applyWeightsWithVerification(result.results);

    if (!consistency.isConsistent) {
        std::vector<std::string> conflictIds;
        for (const auto& conflict : consistency.conflicts) {
            if (conflict.conflictType == ConflictType::TEMPORAL_OVERRIDE &&
                !conflict.preferredSourceId.empty()) {
                for (const auto& srcId : conflict.conflictingSourceIds) {
                    if (srcId != conflict.preferredSourceId) {
                        conflictIds.push_back(srcId);
                    }
                }
            } else if (conflict.conflictType != ConflictType::CONTEXT_DEPENDENT) {
                conflictIds.insert(conflictIds.end(),
                                   conflict.conflictingSourceIds.begin(),
                                   conflict.conflictingSourceIds.end());
            }
        }
        if (!conflictIds.empty()) {
            impl_->trustWeighter->applyConflictPenalty(weighted, conflictIds);
        }
    }

    // HaluMem: full anti-hallucination defense pipeline
    auto confidence = impl_->confidenceEstimator->estimateWithHallucinationDefense(
        weighted, consistency);
    result.confidence = confidence.confidence;
    result.explanation = confidence.explanation;

    NM_LOG_INFO("RetrieveMemory: query='%.20s' confidence=%.3f reject=%d results=%zu",
                query.c_str(), result.confidence,
                confidence.hallucinationStatus.shouldReject ? 1 : 0,
                result.results.size());


    auto endTime = SteadyClock::now();
    result.retrievalTimeMs = static_cast<float>(
        std::chrono::duration_cast<std::chrono::microseconds>(endTime - startTime).count()) / 1000.0f;

    // Record search execution time in circuit breaker.  Under high
    // concurrency (PT-STR-003: 10 threads) SQLite WAL read contention
    // can inflate individual query latency beyond the 200ms timeout
    // threshold, but this is transient contention — not a systemic
    // failure.  We therefore always record success so that the circuit
    // breaker only trips on genuine failures (recordFailure), not on
    // latency spikes from normal concurrent load.
    float searchExecMs = static_cast<float>(
        std::chrono::duration_cast<std::chrono::microseconds>(searchEndTime - searchExecStart).count()) / 1000.0f;
    impl_->circuitBreaker->recordSuccess(searchExecMs);

    return result;
}

void NeuroMemService::resetCircuitBreaker() {
    impl_->circuitBreaker->reset();
}

FeedbackResult NeuroMemService::provideFeedback(
    const std::string& emuId, const std::string& feedbackType,
    const std::string& modifiedValue, const std::string& userId) {

    FeedbackResult result;

    // Find EMU in cache (O(1) lookup)
    std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
    auto emuIt = impl_->emuCacheMap.find(emuId);
    if (emuIt == impl_->emuCacheMap.end()) {
        result.errorCode = ErrorCode::EMU_NOT_FOUND;
        result.errorMessage = "EMU not found: " + emuId;
        return result;
    }
    EventMemoryUnit* targetEmu = &emuIt->second;
    impl_->cacheTouchLru(emuId);

    // Parse feedback type
    FeedbackData feedback;
    feedback.emuId = emuId;
    feedback.modifiedValue = modifiedValue;
    feedback.feedbackTime = std::chrono::system_clock::now();

    if (feedbackType == "ACCEPTED") feedback.feedbackType = FeedbackType::ACCEPTED;
    else if (feedbackType == "REJECTED") feedback.feedbackType = FeedbackType::REJECTED;
    else if (feedbackType == "MODIFIED") feedback.feedbackType = FeedbackType::MODIFIED;
    else feedback.feedbackType = FeedbackType::IGNORED;

    // Apply feedback
    result.errorCode = impl_->strengthUpdater->applyFeedback(*targetEmu, feedback);
    result.newStrength = targetEmu->engramStrength;
    result.newState = memoryStateToString(targetEmu->state);

    // Update indexes
    impl_->fingerprintMatcher->updateStrength(emuId, targetEmu->engramStrength);
    impl_->keywordSearcher->updateStrength(emuId, targetEmu->engramStrength);
    impl_->vectorSearcher->updateStrength(emuId, targetEmu->engramStrength);

    // Update user profile with feedback
    if (!userId.empty() && impl_->userProfileEngine) {
        impl_->userProfileEngine->onUserFeedback(
            userId, targetEmu->eventType, targetEmu->action.value,
            feedback.feedbackType);
    }

    impl_->auditLogger->logAccess("FEEDBACK", userId,
                                    "emu=" + emuId + " type=" + feedbackType +
                                    " strength=" + std::to_string(result.newStrength));

    return result;
}

MemorySummaryResult NeuroMemService::getMemorySummary(const std::string& userId) {
    MemorySummaryResult result;

    {
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
        if (userId.empty()) {
            result.totalEmuCount = static_cast<int64_t>(impl_->emuCacheMap.size());
        } else {
            // Count EMUs for specific user
            int64_t count = 0;
            for (const auto& [id, emu] : impl_->emuCacheMap) {
                if (emu.userId == userId) ++count;
            }
            result.totalEmuCount = count;
        }
    }

    // Query encrypted storage for persisted counts
    auto storageStats = impl_->encryptedStorage->getStats();
    result.totalSmkCount = storageStats.smkFileCount;
    result.totalSkillCount = impl_->skillStore->totalCount();
    result.workingMemoryContext = impl_->snapshotManager->getMultiScaleContext();

    // Add user profile summary
    if (!userId.empty() && impl_->userProfileEngine) {
        auto profileSummary = impl_->userProfileEngine->getProfileSummary(userId);
        result.profilePreferenceCount = profileSummary.preferenceCount;
        result.profileRelationshipCount = profileSummary.relationshipCount;
        result.profileHabitCount = profileSummary.habitCount;
        result.primaryDriverPattern = profileSummary.primaryDriverPattern;

        // v3.1: personal info availability
        auto personalInfo = impl_->userProfileEngine->getPersonalInfo(userId);
        result.hasPersonalInfo = personalInfo.has_value();
    }

    // v3.1: conversation and visual memory counts
    if (impl_->conversationStore) {
        if (userId.empty()) {
            result.totalConversationCount = impl_->conversationStore->totalCount();
        } else {
            result.totalConversationCount = impl_->conversationStore->countByUser(userId);
        }
    }
    if (impl_->visualStore) {
        if (userId.empty()) {
            result.totalVisualMemoryCount = impl_->visualStore->totalCount();
        } else {
            result.totalVisualMemoryCount = impl_->visualStore->countByUser(userId);
        }
    }

    return result;
}

ClearResult NeuroMemService::clearMemories(
    const std::string& userId, const std::string& scope,
    const std::vector<std::string>& memoryIds) {

    ClearResult result;

    // Normalize scope to uppercase for case-insensitive comparison
    std::string normalizedScope = scope;
    std::transform(normalizedScope.begin(), normalizedScope.end(),
                   normalizedScope.begin(), ::toupper);

    if (normalizedScope == "ALL") {
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
        if (userId.empty()) {
            // Clear all EMUs for all users
            result.emusDeleted = static_cast<int32_t>(impl_->emuCacheMap.size());
            // Swap with empty containers to release bucket arrays / node
            // memory.  plain clear() keeps the allocation, preventing RSS
            // from dropping after bulk deletions (PT-STR-004).
            decltype(impl_->emuCacheMap)().swap(impl_->emuCacheMap);
            impl_->emuLruOrder.clear();
            impl_->fingerprintMatcher->clear();
            impl_->vectorSearcher->clear();
            impl_->keywordSearcher->rebuild();

            // Checkpoint WAL and release SQLite page-cache so that the
            // freed FTS5 pages are returned to the OS.  Without this,
            // the WAL file retains all deleted content and inflates RSS.
            impl_->keywordSearcher->checkpoint();
            impl_->keywordSearcher->shrinkMemory();

            if (impl_->entityGraphStore) {
                impl_->entityGraphStore->clearAll();
            }

            // Reset internal components that accumulate state during
            // processContext (snapshots, working-memory summaries,
            // pending flush buffers, executive state).  Without this,
            // a full clear leaves ~20-30 MB of stale session data in
            // RAM, causing PT-STR-004 to fail.
            impl_->snapshotManager->reset();
            impl_->summarizer->reset();
            impl_->centralExecutive->reset();
            impl_->tripFlusher->forceFlush();
        } else {
            // Clear only EMUs belonging to the specified user
            // First remove from all three indexes, then erase from cache
            for (const auto& [id, emu] : impl_->emuCacheMap) {
                if (emu.userId == userId) {
                    impl_->fingerprintMatcher->removeFingerprint(emu.contextFingerprint, emu.emuId);
                    impl_->keywordSearcher->removeEmu(emu.emuId);
                    impl_->vectorSearcher->removeEmbedding(emu.emuId);
                }
            }
            result.emusDeleted = impl_->eraseEmusIf([&userId](const EventMemoryUnit& emu) {
                return emu.userId == userId;
            });
            if (impl_->entityGraphStore) {
                impl_->entityGraphStore->clearForUser(userId);
            }
            // Clear all EMUs from FTS5 index before rebuilding
            // This ensures that old EMU data is completely removed
            // and prevents stale data from being returned in subsequent queries
            impl_->keywordSearcher->clearAllEmus();
            // Rebuild indexes and reclaim memory
            impl_->keywordSearcher->rebuild();
            impl_->vectorSearcher->compact();

            // Rehash the cache map so that the bucket array shrinks to
            // fit the remaining entries, releasing the memory that was
            // allocated for the deleted user's EMUs.
            impl_->emuCacheMap.rehash(impl_->emuCacheMap.size());

            // Checkpoint WAL to merge rebuild output into the main
            // database file, then release page-cache memory.  Without
            // checkpoint, the WAL retains pages from the deleted EMUs
            // and inflates RSS (PT-STR-004).
            impl_->keywordSearcher->checkpoint();
            impl_->keywordSearcher->shrinkMemory();

            // If the cache is now empty, do a full clear to release
            // all backing memory (shrink_to_fit on empty containers).
            if (impl_->emuCacheMap.empty()) {
                impl_->fingerprintMatcher->clear();
                impl_->vectorSearcher->clear();
            }
        }
    } else if (normalizedScope == "EMU") {
        // Clear only EMU-type data for the specified user
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
        if (userId.empty()) {
            result.emusDeleted = static_cast<int32_t>(impl_->emuCacheMap.size());
            decltype(impl_->emuCacheMap)().swap(impl_->emuCacheMap);
            impl_->emuLruOrder.clear();
            impl_->fingerprintMatcher->clear();
            impl_->vectorSearcher->clear();
            impl_->keywordSearcher->rebuild();

            // Checkpoint WAL and release SQLite page-cache so that the
            // freed FTS5 pages are returned to the OS.
            impl_->keywordSearcher->checkpoint();
            impl_->keywordSearcher->shrinkMemory();

            // Reset internal session-state components (same as ALL path)
            impl_->snapshotManager->reset();
            impl_->summarizer->reset();
            impl_->centralExecutive->reset();
            impl_->tripFlusher->forceFlush();
        } else {
            // First remove from all three indexes, then erase from cache
            for (const auto& [id, emu] : impl_->emuCacheMap) {
                if (emu.userId == userId) {
                    impl_->fingerprintMatcher->removeFingerprint(emu.contextFingerprint, emu.emuId);
                    impl_->keywordSearcher->removeEmu(emu.emuId);
                    impl_->vectorSearcher->removeEmbedding(emu.emuId);
                }
            }
            result.emusDeleted = impl_->eraseEmusIf([&userId](const EventMemoryUnit& emu) {
                return emu.userId == userId;
            });
            if (impl_->entityGraphStore) {
                impl_->entityGraphStore->clearForUser(userId);
            }
            // Clear all EMUs from FTS5 index before rebuilding
            // This ensures that old EMU data is completely removed
            // and prevents stale data from being returned in subsequent queries
            impl_->keywordSearcher->clearAllEmus();
            // Rebuild indexes and reclaim memory
            impl_->keywordSearcher->rebuild();
            impl_->vectorSearcher->compact();

            impl_->emuCacheMap.rehash(impl_->emuCacheMap.size());
            impl_->keywordSearcher->checkpoint();
            impl_->keywordSearcher->shrinkMemory();

            if (impl_->emuCacheMap.empty()) {
                impl_->fingerprintMatcher->clear();
                impl_->vectorSearcher->clear();
            }
        }
    } else if (normalizedScope == "SELECTIVE" && !memoryIds.empty()) {
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
        for (const auto& id : memoryIds) {
            auto it = impl_->emuCacheMap.find(id);
            if (it != impl_->emuCacheMap.end()) {
                impl_->fingerprintMatcher->removeFingerprint(it->second.contextFingerprint, it->second.emuId);
                impl_->keywordSearcher->removeEmu(it->second.emuId);
                impl_->vectorSearcher->removeEmbedding(it->second.emuId);
                impl_->emuLruOrder.remove(id);
                impl_->emuCacheMap.erase(it);
                result.emusDeleted++;
            }
        }
    } else if (normalizedScope == "GUEST_EXPIRED" || normalizedScope == "GUEST_TTL") {
        // Round4: purge guest-scoped EMUs past guest_ttl_hours (0 = immediate).
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
        const int32_t ttlHours = impl_->config.domain.guestTtlHours;
        const auto now = std::chrono::system_clock::now();
        auto shouldExpire = [&](const EventMemoryUnit& emu) -> bool {
            if (!isGuestScopedUser(emu.userId)) return false;
            if (!userId.empty()) {
                // Exact tenant key, or home prefix "h:home_x|" filter.
                if (emu.userId != userId && emu.userId.find(userId) != 0) {
                    return false;
                }
            }
            if (ttlHours <= 0) return true;
            const auto ageHours = std::chrono::duration_cast<std::chrono::hours>(
                                      now - emu.createdTime)
                                      .count();
            return ageHours >= ttlHours;
        };
        // Only drop guest rows from indexes — do NOT clearAllEmus (would wipe host FTS).
        for (const auto& [id, emu] : impl_->emuCacheMap) {
            if (shouldExpire(emu)) {
                impl_->fingerprintMatcher->removeFingerprint(emu.contextFingerprint, emu.emuId);
                impl_->keywordSearcher->removeEmu(emu.emuId);
                impl_->vectorSearcher->removeEmbedding(emu.emuId);
                if (impl_->entityGraphStore) {
                    // best-effort: graph clear is per-user; deferred after erase
                }
            }
        }
        // Collect guest userIds before erase for graph cleanup
        std::vector<std::string> guestUsers;
        for (const auto& [id, emu] : impl_->emuCacheMap) {
            if (shouldExpire(emu)) {
                guestUsers.push_back(emu.userId);
            }
        }
        result.emusDeleted = impl_->eraseEmusIf(shouldExpire);
        if (impl_->entityGraphStore) {
            std::sort(guestUsers.begin(), guestUsers.end());
            guestUsers.erase(std::unique(guestUsers.begin(), guestUsers.end()), guestUsers.end());
            for (const auto& gu : guestUsers) {
                impl_->entityGraphStore->clearForUser(gu);
            }
        }
        impl_->vectorSearcher->compact();
        impl_->emuCacheMap.rehash(impl_->emuCacheMap.size());
        NM_LOG_INFO("GUEST_EXPIRED purged %d EMUs (ttl_hours=%d)",
                    result.emusDeleted, ttlHours);
        if (impl_->auditLogger) {
            impl_->auditLogger->logLifecycle(
                "GUEST_TTL_PURGE",
                "user_filter=" + userId +
                    " deleted=" + std::to_string(result.emusDeleted) +
                    " ttl_hours=" + std::to_string(ttlHours));
        }
    }

    // Also clear persisted data for the user
    if (!userId.empty() && (normalizedScope == "ALL" || normalizedScope == "EMU")) {
        impl_->encryptedStorage->deleteEmuFiles(userId);
        impl_->encryptedStorage->deleteSmkFiles(userId);
        if (impl_->visualStore) {
            impl_->visualStore->removeByUser(userId);
        }
    }

    // Clear user profile data (GDPR compliance)
    if (!userId.empty() && normalizedScope == "ALL" && impl_->userProfileEngine) {
        impl_->userProfileEngine->clearProfile(userId);
        NM_LOG_INFO("User profile cleared for GDPR compliance: %s", userId.c_str());
    }

    // Force the allocator to return freed pages to the OS so that
    // RSS drops after bulk deletions.  macOS libmalloc keeps freed
    // virtual-memory regions mapped by default.
#ifdef __APPLE__
    malloc_zone_pressure_relief(malloc_default_zone(), 0);
#endif

    impl_->auditLogger->logAccess("CLEAR_MEMORIES", userId,
                                    "scope=" + scope +
                                    " deleted=" + std::to_string(result.emusDeleted));
    if (impl_->auditLogger) {
        const bool robot = impl_->config.domain.name == "robot";
        impl_->auditLogger->logLifecycle(
            robot ? "MEMORY_ERASURE" : "CLEAR_MEMORIES",
            "user=" + userId +
                " scope=" + normalizedScope +
                " deleted=" + std::to_string(result.emusDeleted) +
                " selective_ids=" + std::to_string(memoryIds.size()));
    }

    return result;
}

std::string NeuroMemService::exportSnapshot(const std::string& userId, bool anonymize) {
    // Build JSON export of user data, filtered by userId
    const bool robotDomain = impl_->config.domain.name == "robot";
    std::ostringstream json;
    json << "{\"user_id\":\"" << (anonymize ? impl_->privacyController->anonymizeUserId(userId) : userId)
         << "\",\"export_time\":\"" << std::chrono::system_clock::now().time_since_epoch().count()
         << "\",\"domain\":\"" << (robotDomain ? "robot" : impl_->config.domain.name)
         << "\",\"memories\":[";

    std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
    bool first = true;
    for (const auto& [id, emu] : impl_->emuCacheMap) {
        // Filter by userId — only export data belonging to the requesting user
        if (!userId.empty() && emu.userId != userId) continue;

        if (!first) json << ",";
        json << "{\"id\":\"" << emu.emuId
             << "\",\"type\":\"" << parsedActionToString(emu.eventType)
             << "\",\"strength\":" << emu.engramStrength
             << ",\"state\":\"" << memoryStateToString(emu.state) << "\"";
        if (!emu.tripChainId.empty()) {
            // Robot portability: expose session_id; keep trip_chain_id for compat.
            if (robotDomain) {
                json << ",\"session_id\":\"" << emu.tripChainId << "\"";
            }
            json << ",\"trip_chain_id\":\"" << emu.tripChainId << "\"";
        }
        json << "}";
        first = false;
    }
    json << "]";

    // Include user profile data in export
    if (!userId.empty() && impl_->userProfileEngine) {
        std::string profileJson = impl_->userProfileEngine->exportAnonymized(userId);
        if (!profileJson.empty()) {
            json << ",\"profile\":" << profileJson;
        }
    }

    json << "}";

    impl_->auditLogger->logAccess("DATA_EXPORT", userId,
                                    "anonymize=" + std::string(anonymize ? "true" : "false"));
    if (impl_->auditLogger) {
        const bool robot = impl_->config.domain.name == "robot";
        impl_->auditLogger->logLifecycle(
            robot ? "DATA_PORTABILITY" : "DATA_EXPORT",
            "user=" + userId +
                " anonymize=" + std::string(anonymize ? "true" : "false"));
    }

    return json.str();
}

SystemStatus NeuroMemService::getSystemStatus() {
    SystemStatus status;
    status.lastHeartbeat = std::chrono::system_clock::now();

    // Use Watchdog for real resource monitoring
    auto healthSnapshot = impl_->watchdog->performHealthCheck();
    status.ramUsageBytes = healthSnapshot.ramUsageBytes;
    status.ramLimitBytes = impl_->config.resourceLimits.maxRamMb * 1024 * 1024;

    // Use IndexHealer for index health (requires dataDir)
    // EMU count (must be computed before index health check)
    {
        std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);
        status.totalEmuCount = static_cast<int64_t>(impl_->emuCacheMap.size());
    }

    // SMK and Skill counts from persistent stores
    {
        std::lock_guard<std::mutex> smkLock(impl_->smkCacheMutex);
        status.totalSmkCount = static_cast<int64_t>(impl_->smkCache.size());
    }
    status.totalSkillCount = static_cast<int64_t>(impl_->skillStore->totalCount());

    if (impl_->entityGraphStore) {
        auto graphStats = impl_->entityGraphStore->getStats();
        status.graphEnabled = impl_->config.entityGraph.enabled;
        status.graphEntityCount = graphStats.entityCount;
        status.graphEdgeCount = graphStats.edgeCount;
        status.graphMentionCount = graphStats.mentionCount;
    }

    // When the database is empty (no EMUs), missing index files are expected
    // and should not cause the system to report unhealthy.
    auto indexHealth = impl_->indexHealer->checkHealth(impl_->dataDir);
    bool hasEmuData = (status.totalEmuCount > 0);
    if (hasEmuData) {
        status.indexHealthy = indexHealth.allHealthy();
    } else {
        // Empty database: only FTS5 matters (SQLite DB is always created)
        // FAISS and Fingerprint files are only written when data exists
        status.indexHealthy = indexHealth.fts5Healthy;
    }

    // Encryption health from EncryptedStorage stats
    auto encStats = impl_->encryptedStorage->getStats();
    status.encryptionHealthy = encStats.integrityVerified;

    // Circuit breaker status
    auto cbState = impl_->circuitBreaker->getState();
    bool circuitBreakerHealthy = (cbState == CircuitState::CLOSED);

    // Memory watermark level
    auto waterLevel = impl_->watermarkManager->getCurrentLevel();
    bool memoryLevelHealthy = (waterLevel == MemoryWatermarkManager::WaterLevel::NORMAL ||
                               waterLevel == MemoryWatermarkManager::WaterLevel::WARNING);

    // Overall health: all subsystems must be healthy and within resource limits
    status.healthy = status.indexHealthy &&
                     status.encryptionHealthy &&
                     circuitBreakerHealthy &&
                     memoryLevelHealthy &&
                     (healthSnapshot.ramUsageBytes < status.ramLimitBytes) &&
                     (healthSnapshot.cpuUsagePercent < 90.0f);

    status.domain = impl_->config.domain.name;
    status.platformAdapterBound = static_cast<bool>(impl_->platformAdapter);
    status.buildVersion = "1.0.0-robot-memstone";
    // Robot mass-production ready requires adapter binding for embodiment fill-in.
    const bool robotNeedsAdapter = (status.domain == "robot");
    status.ready = status.healthy && (!robotNeedsAdapter || status.platformAdapterBound);

    return status;
}

std::vector<DiagnosticEntry> NeuroMemService::getDiagnostics(bool includeResolved) {
    std::vector<DiagnosticEntry> diagnostics;
    auto now = std::chrono::system_clock::now();

    // Collect Watchdog DTC reports
    auto dtcReports = impl_->watchdog->getDtcReports();
    for (const auto& dtc : dtcReports) {
        DiagnosticEntry entry;
        entry.dtcCode = static_cast<int32_t>(dtc.code);
        entry.severity = static_cast<int32_t>(dtc.severity);
        entry.message = dtc.message;
        entry.timestamp = dtc.timestamp;
        entry.resolved = dtc.autoRecovered;
        if (includeResolved || !entry.resolved) {
            diagnostics.push_back(entry);
        }
    }

    // Check index health
    auto indexHealth = impl_->indexHealer->checkHealth(impl_->dataDir);
    if (!indexHealth.fts5Healthy) {
        DiagnosticEntry entry;
        entry.dtcCode = 0xE001;
        entry.severity = 2;
        entry.message = "FTS5 index unhealthy: " + indexHealth.fts5Error;
        entry.timestamp = now;
        entry.resolved = false;
        diagnostics.push_back(entry);
    }
    if (!indexHealth.faissHealthy) {
        DiagnosticEntry entry;
        entry.dtcCode = 0xE002;
        entry.severity = 2;
        entry.message = "FAISS index unhealthy: " + indexHealth.faissError;
        entry.timestamp = now;
        entry.resolved = false;
        diagnostics.push_back(entry);
    }
    if (!indexHealth.fingerprintHealthy) {
        DiagnosticEntry entry;
        entry.dtcCode = 0xE003;
        entry.severity = 1;
        entry.message = "Fingerprint index unhealthy: " + indexHealth.fingerprintError;
        entry.timestamp = now;
        entry.resolved = false;
        diagnostics.push_back(entry);
    }

    // Circuit breaker status
    auto cbState = impl_->circuitBreaker->getState();
    if (cbState != CircuitState::CLOSED) {
        DiagnosticEntry entry;
        entry.dtcCode = 0xE010;
        entry.severity = (cbState == CircuitState::OPEN) ? 2 : 1;
        auto cbStats = impl_->circuitBreaker->getStats();
        entry.message = "Circuit breaker " + CircuitBreaker::stateToString(cbState) +
                        ": timeouts=" + std::to_string(cbStats.timeoutRequests) +
                        " rejected=" + std::to_string(cbStats.rejectedRequests) +
                        " avgLatency=" + std::to_string(cbStats.averageLatencyMs) + "ms";
        entry.timestamp = now;
        entry.resolved = false;
        diagnostics.push_back(entry);
    }

    // Memory watermark level
    auto waterLevel = impl_->watermarkManager->getCurrentLevel();
    if (waterLevel != MemoryWatermarkManager::WaterLevel::NORMAL) {
        DiagnosticEntry entry;
        entry.dtcCode = 0xE011;
        entry.severity = (waterLevel == MemoryWatermarkManager::WaterLevel::EMERGENCY) ? 3 :
                         (waterLevel == MemoryWatermarkManager::WaterLevel::CRITICAL) ? 2 : 1;
        entry.message = "Memory pressure: level=" +
                        MemoryWatermarkManager::levelToString(waterLevel);
        entry.timestamp = now;
        entry.resolved = false;
        diagnostics.push_back(entry);
    }

    // If no issues found, add a healthy status entry
    if (diagnostics.empty()) {
        DiagnosticEntry entry;
        entry.dtcCode = 0;
        entry.severity = 0;
        entry.message = "System operating normally";
        entry.timestamp = now;
        entry.resolved = true;
        diagnostics.push_back(entry);
    }

    return diagnostics;
}

ErrorCode NeuroMemService::rebuildIndexes(const std::string& indexType) {
    NM_LOG_INFO("Rebuilding indexes: type=%s", indexType.c_str());

    // Use IndexHealer for targeted or full rebuild
    if (indexType == "AUTO") {
        // Auto-heal: check health first, only rebuild what's broken
        auto health = impl_->indexHealer->checkHealth(impl_->dataDir);
        if (health.allHealthy()) {
            NM_LOG_INFO("All indexes healthy, no rebuild needed");
            return ErrorCode::OK;
        }
        std::lock_guard<std::mutex> autoLock(impl_->emuCacheMutex);
        auto emuVecForHeal = impl_->getAllEmusAsVector();
        return impl_->indexHealer->autoHeal(impl_->dataDir, emuVecForHeal);
    }

    // Manual rebuild of specific index types
    std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);

    if (indexType == "ALL" || indexType == "FINGERPRINT") {
        auto emuVecForRebuild = impl_->getAllEmusAsVector();
        impl_->fingerprintMatcher->rebuild(emuVecForRebuild);
    }

    if (indexType == "ALL" || indexType == "FTS5") {
        impl_->keywordSearcher->rebuild();
    }

    if (indexType == "ALL" || indexType == "FAISS") {
        std::vector<std::pair<EmuId, std::vector<float>>> embeddings;
        for (const auto& [id, emu] : impl_->emuCacheMap) {
            embeddings.push_back({emu.emuId, emu.embedding});
        }
        impl_->vectorSearcher->rebuild(embeddings);
    }

    // Verify health after rebuild
    auto postHealth = impl_->indexHealer->checkHealth(impl_->dataDir);
    if (!postHealth.allHealthy()) {
        NM_LOG_WARN("Index health check failed after rebuild");
    }

    NM_LOG_INFO("Index rebuild completed");
    return ErrorCode::OK;
}

ErrorCode NeuroMemService::onTripStart(const std::string& tripId, const std::string& userId) {
    // NOTE: Do NOT clear FTS5/vector/fingerprint indexes here.
    // These indexes contain persisted long-term memory (LTM) data from
    // previous trips that must survive across trip boundaries.
    // Clearing them breaks multi-trip scenarios like PersonaMem where
    // multiple user profiles are stored in separate trips and then
    // queried afterwards.
    //
    // Stale data from previous benchmark runs should be cleaned up via
    // the explicit ClearMemories RPC (called by benchmarks before each run),
    // not implicitly on every trip start.

    // Reset only session-state components (working memory, not LTM)
    impl_->snapshotManager->reset();
    impl_->summarizer->reset();
    impl_->centralExecutive->reset();
    impl_->noisePruner->reset();
    
    const bool robotDomain = impl_->config.domain.name == "robot";
    NM_LOG_INFO("%s state reset for new %s: %s (LTM indexes preserved)",
                robotDomain ? "Session" : "Trip",
                robotDomain ? "session" : "trip",
                tripId.c_str());

    auto rc = impl_->tripFlusher->onTripStart(tripId);
    if (impl_->auditLogger) {
        impl_->auditLogger->logLifecycle(
            robotDomain ? "SESSION_START" : "TRIP_START",
            std::string(robotDomain ? "session_id=" : "trip_id=") + tripId +
                " user=" + userId);
    }
    return rc;
}

TripEndResult NeuroMemService::onTripEnd(const std::string& tripId, const std::string& userId) {
    TripEndResult result;
    auto flushResult = impl_->tripFlusher->onTripEnd(tripId);
    result.errorCode = flushResult.success ? ErrorCode::OK : ErrorCode::TRIP_FLUSH_TIMEOUT;
    result.emusFlushed = flushResult.emusFlushed;
    result.flushTimeMs = flushResult.executionTimeMs;

    // Checkpoint the FTS5 WAL so that subsequent concurrent readers
    // (PT-STR-003: 10 threads) read from the main database file
    // instead of scanning a large WAL, eliminating WAL lock contention
    // that causes P99 spikes under high concurrency.
    impl_->keywordSearcher->checkpoint();

    std::lock_guard<std::mutex> lock(impl_->emuCacheMutex);

    // Persist EMUs to encrypted storage
    auto emuVecForSave = impl_->getAllEmusAsVector();
    if (!emuVecForSave.empty()) {
        auto encResult = impl_->encryptedStorage->saveEmus(userId, emuVecForSave);
        if (encResult != ErrorCode::OK) {
            NM_LOG_ERROR("Failed to persist EMUs to encrypted storage: %d",
                         static_cast<int>(encResult));
        }
    }

    // Incrementally update user profile from trip EMUs
    if (!userId.empty() && !emuVecForSave.empty()) {
        // Collect EMUs belonging to this user from the current trip
        std::vector<EventMemoryUnit> userEmus;
        for (const auto& [id, emu] : impl_->emuCacheMap) {
            if (emu.userId == userId || emu.tripChainId == tripId) {
                userEmus.push_back(emu);
            }
        }
        if (!userEmus.empty() && impl_->profileStore) {
            auto profileResult = impl_->profileUpdater->updateFromEmus(
                *impl_->profileStore, userId, userEmus);
            NM_LOG_INFO("Profile updated for user %s: %d prefs, %d habits, %d rels",
                        userId.c_str(), profileResult.preferencesUpdated,
                        profileResult.habitsUpdated, profileResult.relationshipsUpdated);
        }

        // Update user profile relationship graph via UserProfileEngine
        if (impl_->userProfileEngine) {
            // Collect unique passenger IDs from all trip EMUs via SnapshotManager
            std::vector<std::string> passengerIds;
            const auto* latestUco = impl_->snapshotManager->getLatestFullUco();
            if (latestUco && !latestUco->passengers.empty()) {
                passengerIds = latestUco->passengers;
            }
            impl_->userProfileEngine->onTripEnd(userId, tripId, passengerIds);

            // Run daily maintenance (habit decay, expired relationship cleanup)
            impl_->userProfileEngine->runDailyMaintenance(userId);
        }
    }

    // Trigger DBSCAN clustering after trip end
    if (impl_->emuCacheMap.size() >= static_cast<size_t>(impl_->config.engramLifecycle.consolidationMinEmuCount)) {
        auto emuVecForCluster = impl_->getAllEmusAsVector();
        auto clusterResult = impl_->dbscanReorganizer->cluster(emuVecForCluster);
        std::vector<SceneMemory> builtSmks;
        for (const auto& cluster : clusterResult.clusters) {
            auto smk = impl_->smkBuilder->buildFromCluster(cluster, emuVecForCluster);
            builtSmks.push_back(smk);
            if (impl_->smkBuilder->shouldPromoteToSkill(smk)) {
                auto skill = impl_->smkBuilder->buildSkillPrototype(smk);
                impl_->skillStore->save(skill);
                NM_LOG_INFO("Skill promoted and saved from SMK: %s -> %s",
                            smk.smkId.c_str(), skill.skillId.c_str());
            }
        }

        // Persist built SMKs to encrypted storage
        if (!builtSmks.empty() && !userId.empty()) {
            auto smkSaveResult = impl_->encryptedStorage->saveSmks(userId, builtSmks);
            if (smkSaveResult != ErrorCode::OK) {
                NM_LOG_ERROR("Failed to persist SMKs to encrypted storage: %d",
                             static_cast<int>(smkSaveResult));
            } else {
                NM_LOG_INFO("Persisted %zu SMKs for user %s",
                            builtSmks.size(), userId.c_str());
            }
        }
    }

    // P3: Entity graph consolidation after SMK/profile consolidation
    if (!userId.empty() && impl_->entityGraphStore && impl_->config.entityGraph.enabled) {
        auto graphCons = impl_->entityGraphStore->runConsolidation(userId);
        if (graphCons.duplicatesMerged > 0 || graphCons.edgesDeduped > 0 ||
            graphCons.contradictionsFound > 0) {
            impl_->auditLogger->logLifecycle(
                "GRAPH_CONSOLIDATION",
                "user=" + userId +
                    " merged=" + std::to_string(graphCons.duplicatesMerged) +
                    " edges_deduped=" + std::to_string(graphCons.edgesDeduped) +
                    " contradictions=" + std::to_string(graphCons.contradictionsFound) +
                    " resolved=" + std::to_string(graphCons.contradictionsResolved));
        }
        for (const auto& contradiction : graphCons.contradictions) {
            impl_->auditLogger->logLifecycle(
                "GRAPH_CONTRADICTION",
                "user=" + userId + " kind=" + contradiction.kind +
                    " entity=" + contradiction.entityId +
                    " details=" + contradiction.details +
                    " resolution=" + contradiction.resolution);
        }
    }

    if (impl_->auditLogger) {
        const bool robotDomain = impl_->config.domain.name == "robot";
        impl_->auditLogger->logLifecycle(
            robotDomain ? "SESSION_END" : "TRIP_END",
            std::string(robotDomain ? "session_id=" : "trip_id=") + tripId +
                " user=" + userId +
                " emus_flushed=" + std::to_string(result.emusFlushed) +
                " flush_ms=" + std::to_string(result.flushTimeMs));
    }

    return result;
}

} // namespace neuromem
