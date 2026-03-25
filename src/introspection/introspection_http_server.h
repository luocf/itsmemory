#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>

#include "common/error_codes.h"

namespace neuromem {

class RuntimeIntrospector;

// Lightweight HTTP/1.1 server for the introspection dashboard.
// Uses raw POSIX sockets — no external HTTP library dependency.
// Binds only to 127.0.0.1 for security isolation.
class IntrospectionHttpServer {
public:
    IntrospectionHttpServer(int32_t port,
                             std::shared_ptr<RuntimeIntrospector> introspector);
    ~IntrospectionHttpServer();

    // Non-copyable
    IntrospectionHttpServer(const IntrospectionHttpServer&) = delete;
    IntrospectionHttpServer& operator=(const IntrospectionHttpServer&) = delete;

    // Start the HTTP server in a background thread
    ErrorCode startAsync();

    // Stop the server and join the background thread
    void stop();

    // Check if the server is currently running
    bool isRunning() const { return running_.load(std::memory_order_relaxed); }

    // Get the bound address string (e.g. "127.0.0.1:9090")
    std::string getAddress() const;

private:
    int32_t port_;
    std::shared_ptr<RuntimeIntrospector> introspector_;
    std::atomic<bool> running_{false};
    std::thread serverThread_;
    int serverSocket_ = -1;

    // Main accept loop (runs in background thread)
    void acceptLoop();

    // Handle a single client connection
    void handleConnection(int clientSocket);

    // Parse an HTTP request from the socket
    struct HttpRequest {
        std::string method;
        std::string path;
        std::string query;
        std::string body;
        std::string contentType;
    };
    HttpRequest parseRequest(int clientSocket);

    // Route the request to the appropriate handler
    void routeRequest(int clientSocket, const HttpRequest& request);

    // === API Handlers ===
    void handleDashboardPage(int clientSocket);
    void handleStaticCss(int clientSocket);
    void handleStaticJs(int clientSocket);
    void handleApiOverview(int clientSocket);
    void handleApiTopology(int clientSocket);
    void handleApiTraces(int clientSocket, const std::string& query);
    void handleApiTraceDetail(int clientSocket, const std::string& traceId);
    void handleApiMetrics(int clientSocket);
    void handleApiMemory(int clientSocket);
    void handleApiDataFlow(int clientSocket);
    void handleApiEvents(int clientSocket);
    void handleApiConfigTracing(int clientSocket, const std::string& body);
    void handleApiSimulate(int clientSocket, const std::string& body);
    
    // === Benchmark API Handlers ===
    void handleBenchmarkPage(int clientSocket);
    void handleBenchmarkProgress(int clientSocket);
    void handleBenchmarkResults(int clientSocket);
    void handleBenchmarkPersona(int clientSocket);
    void handleBenchmarkRun(int clientSocket);

    // === Response Helpers ===
    void sendResponse(int clientSocket, int statusCode,
                      const std::string& contentType,
                      const std::string& body);
    void sendJsonResponse(int clientSocket, int statusCode, const std::string& json);
    void sendHtmlResponse(int clientSocket, int statusCode, const std::string& html);
    void sendCssResponse(int clientSocket, const std::string& css);
    void sendJsResponse(int clientSocket, const std::string& js);
    void sendNotFound(int clientSocket);
    void sendMethodNotAllowed(int clientSocket);

    // Extract a path parameter (e.g. "/api/v1/traces/tr_123" → "tr_123")
    static std::string extractPathParam(const std::string& path,
                                         const std::string& prefix);

    // Extract query parameter value
    static std::string getQueryParam(const std::string& query,
                                      const std::string& paramName,
                                      const std::string& defaultValue = "");
};

} // namespace neuromem
