#pragma once

#include <memory>
#include <optional>
#include <string>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

// Forward declarations for all engine components
namespace neuromem {

class PlatformAdapter;

class UcoValidator;
class NoisePruner;
class AttentionGate;
class SnapshotManager;
class MultiScaleSummarizer;
class CentralExecutive;
class EmuGenerator;
class StateMachine;
class StrengthUpdater;
class DbscanReorganizer;
class SmkBuilder;
class PreferenceConflictDetector;
class ConsolidationTrigger;
class UserProfileStore;
class UserProfileEngine;
class FingerprintMatcher;
class KeywordSearcher;
class VectorSearcher;
class FusionRanker;
class ContextCompressor;
class EntityGraphStore;
class GraphSearcher;
class DecayScheduler;
class ValueAssessor;
class ComplianceCleaner;
class EvidenceChecker;
class TrustWeighter;
class ConfidenceEstimator;
class PrivacyController;
class TripFlusher;
class HmacVerifier;
class AuditLogger;

// Service request/response types (independent of gRPC proto)
struct ProcessContextResult {
    ErrorCode errorCode = ErrorCode::OK;
    std::string errorMessage;
    EmuId emuId;
    SuggestedAction suggestedAction;
    float processingTimeMs = 0.0f;
    std::string decisionPath;
};

struct RetrieveMemoryResult {
    ErrorCode errorCode = ErrorCode::OK;
    std::string errorMessage;
    std::vector<RetrievalResultItem> results;
    float retrievalTimeMs = 0.0f;
    Confidence confidence = 0.0f;
    std::string explanation;
};

struct FeedbackResult {
    ErrorCode errorCode = ErrorCode::OK;
    std::string errorMessage;
    Strength newStrength = 0.0f;
    std::string newState;
};

struct MemorySummaryResult {
    ErrorCode errorCode = ErrorCode::OK;
    int64_t totalEmuCount = 0;
    int64_t totalSmkCount = 0;
    int64_t totalSkillCount = 0;
    std::string workingMemoryContext;

    // User profile summary
    int32_t profilePreferenceCount = 0;
    int32_t profileRelationshipCount = 0;
    int32_t profileHabitCount = 0;
    std::string primaryDriverPattern;

    // v3.1: new memory type counts
    int64_t totalConversationCount = 0;
    int64_t totalVisualMemoryCount = 0;
    bool hasPersonalInfo = false;
};

struct ClearResult {
    ErrorCode errorCode = ErrorCode::OK;
    int32_t emusDeleted = 0;
    int32_t smksDeleted = 0;
    int32_t skillsDeleted = 0;
};

struct TripEndResult {
    ErrorCode errorCode = ErrorCode::OK;
    int32_t emusFlushed = 0;
    float flushTimeMs = 0.0f;
};

struct EmbodimentStateView {
    ErrorCode errorCode = ErrorCode::OK;
    std::string errorMessage;
    std::string placeId;
    float batteryPercent = 100.0f;
    float ambientTemperatureC = 22.0f;
    int32_t humanCount = 1;
    std::string mode;
    std::string homeId;
    std::string robotId;
    bool emergencyStop = false;
    float stressProxy = 0.0f;
    std::string userId;
    bool sessionActive = false;
    std::string sessionId;
};

struct EmbodimentUpdateRequest {
    // Empty optional means "leave unchanged".
    std::optional<std::string> placeId;
    std::optional<float> batteryPercent;
    std::optional<float> ambientTemperatureC;
    std::optional<int32_t> humanCount;
    std::optional<std::string> mode;
    std::optional<std::string> homeId;
    std::optional<std::string> robotId;
    std::optional<bool> emergencyStop;
    std::optional<float> stressProxy;
    std::optional<std::string> userId;
    std::string stateJson;  // optional merge patch
    bool startSession = false;
    std::string sessionId;
};

// NeuroMem Service - core business logic orchestrator
// Coordinates all layers and engines to process requests
class NeuroMemService {
public:
    explicit NeuroMemService(const Config& config);
    ~NeuroMemService();

    // Initialize all components
    ErrorCode initialize(const std::string& dataDir);

    // Shutdown all components
    void shutdown();

    // === 11 gRPC interface implementations ===

    ProcessContextResult processContext(const std::string& ucoJson);

    RetrieveMemoryResult retrieveMemory(const std::string& query,
                                          const std::string& userId,
                                          const std::string& fingerprint,
                                          int32_t maxResults,
                                          const std::string& taskType);

    FeedbackResult provideFeedback(const std::string& emuId,
                                     const std::string& feedbackType,
                                     const std::string& modifiedValue,
                                     const std::string& userId);

    MemorySummaryResult getMemorySummary(const std::string& userId);

    ClearResult clearMemories(const std::string& userId,
                                const std::string& scope,
                                const std::vector<std::string>& memoryIds);

    std::string exportSnapshot(const std::string& userId, bool anonymize);

    SystemStatus getSystemStatus();

    std::vector<DiagnosticEntry> getDiagnostics(bool includeResolved);

    ErrorCode rebuildIndexes(const std::string& indexType);

    ErrorCode onTripStart(const std::string& tripId, const std::string& userId);

    TripEndResult onTripEnd(const std::string& tripId, const std::string& userId);

    // Robot aliases
    ErrorCode onSessionStart(const std::string& sessionId, const std::string& userId) {
        return onTripStart(sessionId, userId);
    }
    TripEndResult onSessionEnd(const std::string& sessionId, const std::string& userId) {
        return onTripEnd(sessionId, userId);
    }

    // Optional embodiment source for RCO field fill-in (robot domain).
    void setPlatformAdapter(std::shared_ptr<PlatformAdapter> adapter);

    // Middleware / ROS bridge: push live embodiment into PlatformAdapter.
    EmbodimentStateView updateEmbodimentState(const EmbodimentUpdateRequest& req);
    EmbodimentStateView getEmbodimentState() const;

    // Reset circuit breaker to CLOSED state (used by stress tests to
    // isolate test cases from each other's timeout history).
    void resetCircuitBreaker();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace neuromem
