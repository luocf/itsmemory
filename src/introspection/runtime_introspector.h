#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

class NeuroMemService;

// RuntimeIntrospector aggregates trace data, metrics, and memory state
// into JSON payloads consumed by the Dashboard UI.
// It also manages SSE (Server-Sent Events) subscribers for real-time push.
class RuntimeIntrospector {
public:
    explicit RuntimeIntrospector(std::shared_ptr<NeuroMemService> service);
    ~RuntimeIntrospector();

    // === Dashboard data endpoints ===

    // System overview: request counts, latency stats, memory counts, RAM usage
    std::string getSystemOverviewJson() const;

    // Module topology: nodes, edges, layers with real-time latency data
    std::string getModuleTopologyJson() const;

    // Recent trace list (newest first)
    std::string getRecentTracesJson(int32_t count = 50) const;

    // Single trace detail with full span tree
    std::string getTraceDetailJson(const std::string& traceId) const;

    // Performance metrics snapshot from Metrics singleton
    std::string getPerformanceMetricsJson() const;

    // Memory state: EMU/SMK/Skill counts, state distributions
    std::string getMemoryStateJson() const;

    // Data flow animation data for the most recent trace
    std::string getDataFlowAnimationJson() const;

    // === SSE subscriber management ===

    // Register a new SSE subscriber, returns subscriber ID
    int32_t registerSubscriber();

    // Unregister a subscriber
    void unregisterSubscriber(int32_t subscriberId);

    // Poll pending events for a subscriber (non-blocking)
    std::vector<std::string> pollEvents(int32_t subscriberId);

    // Notify all subscribers of a new trace completion
    void notifyTraceCompleted(const std::string& traceId);

    // Notify all subscribers of a status update
    void notifyStatusUpdate();

    // Simulate a processContext request to generate trace data for the dashboard.
    // If ucoJson is empty, uses a built-in sample UCO.
    // Returns the JSON result of the processContext call.
    std::string simulateProcessContext(const std::string& ucoJson);

    // Simulate a retrieveMemory request to generate trace data.
    std::string simulateRetrieveMemory(const std::string& query,
                                        const std::string& userId);

    // Maximum number of concurrent SSE subscribers
    static constexpr int32_t kMaxSubscribers = 5;

    // Maximum queued events per subscriber before oldest are dropped
    static constexpr int32_t kMaxQueuedEvents = 100;

private:
    std::shared_ptr<NeuroMemService> service_;

    // SSE subscriber state
    struct Subscriber {
        int32_t subscriberId;
        std::queue<std::string> eventQueue;
        Timestamp lastPollTime;
    };

    mutable std::mutex subscriberMutex_;
    std::unordered_map<int32_t, Subscriber> subscribers_;
    std::atomic<int32_t> nextSubscriberId_{1};

    // Broadcast a formatted SSE event to all subscribers
    void broadcastEvent(const std::string& eventType, const std::string& dataJson);

    // Build the static topology (nodes + edges) — cached after first call
    mutable std::string cachedTopologyJson_;
    mutable bool topologyCached_ = false;
    std::string buildTopologyJson() const;
};

} // namespace neuromem
