#include "introspection/introspection_http_server.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <sstream>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/select.h>

// macOS does not define MSG_NOSIGNAL; use SO_NOSIGPIPE on the socket instead
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

#include "common/logger.h"
#include "introspection/runtime_introspector.h"
#include "introspection/trace_collector.h"
#include "introspection/embedded_resources.h"

namespace neuromem {

IntrospectionHttpServer::IntrospectionHttpServer(
        int32_t port,
        std::shared_ptr<RuntimeIntrospector> introspector)
    : port_(port)
    , introspector_(std::move(introspector)) {}

IntrospectionHttpServer::~IntrospectionHttpServer() {
    stop();
}

ErrorCode IntrospectionHttpServer::startAsync() {
    // Create socket
    serverSocket_ = socket(AF_INET, SOCK_STREAM, 0);
    if (serverSocket_ < 0) {
        NM_LOG_ERROR("Introspection HTTP: failed to create socket: %s", strerror(errno));
        return ErrorCode::INTERNAL_ERROR;
    }

    // Allow address reuse
    int optionValue = 1;
    setsockopt(serverSocket_, SOL_SOCKET, SO_REUSEADDR, &optionValue, sizeof(optionValue));

    // Bind to localhost only
    struct sockaddr_in serverAddress{};
    serverAddress.sin_family = AF_INET;
    serverAddress.sin_port = htons(static_cast<uint16_t>(port_));
    inet_pton(AF_INET, "127.0.0.1", &serverAddress.sin_addr);

    if (bind(serverSocket_, reinterpret_cast<struct sockaddr*>(&serverAddress),
             sizeof(serverAddress)) < 0) {
        NM_LOG_ERROR("Introspection HTTP: failed to bind to port %d: %s",
                     port_, strerror(errno));
        close(serverSocket_);
        serverSocket_ = -1;
        return ErrorCode::INTERNAL_ERROR;
    }

    if (listen(serverSocket_, 10) < 0) {
        NM_LOG_ERROR("Introspection HTTP: failed to listen: %s", strerror(errno));
        close(serverSocket_);
        serverSocket_ = -1;
        return ErrorCode::INTERNAL_ERROR;
    }

    running_.store(true, std::memory_order_relaxed);
    serverThread_ = std::thread(&IntrospectionHttpServer::acceptLoop, this);

    NM_LOG_INFO("Introspection HTTP server started on 127.0.0.1:%d", port_);
    return ErrorCode::OK;
}

void IntrospectionHttpServer::stop() {
    running_.store(false, std::memory_order_relaxed);

    if (serverSocket_ >= 0) {
        // Closing the socket will unblock accept()
        shutdown(serverSocket_, SHUT_RDWR);
        close(serverSocket_);
        serverSocket_ = -1;
    }

    if (serverThread_.joinable()) {
        serverThread_.join();
    }
}

std::string IntrospectionHttpServer::getAddress() const {
    return "127.0.0.1:" + std::to_string(port_);
}

void IntrospectionHttpServer::acceptLoop() {
    while (running_.load(std::memory_order_relaxed)) {
        // Use select() with timeout so we can check the running flag periodically
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(serverSocket_, &readSet);

        struct timeval timeout{};
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        int selectResult = select(serverSocket_ + 1, &readSet, nullptr, nullptr, &timeout);
        if (selectResult < 0) {
            if (errno == EINTR || errno == EBADF) break;
            continue;
        }
        if (selectResult == 0) continue; // timeout, check running flag

        struct sockaddr_in clientAddress{};
        socklen_t clientAddressLength = sizeof(clientAddress);
        int clientSocket = accept(serverSocket_,
                                   reinterpret_cast<struct sockaddr*>(&clientAddress),
                                   &clientAddressLength);
        if (clientSocket < 0) {
            if (running_.load(std::memory_order_relaxed)) {
                NM_LOG_WARN("Introspection HTTP: accept failed: %s", strerror(errno));
            }
            continue;
        }

        // Set read timeout on client socket (5 seconds)
        struct timeval clientTimeout{};
        clientTimeout.tv_sec = 5;
        clientTimeout.tv_usec = 0;
        setsockopt(clientSocket, SOL_SOCKET, SO_RCVTIMEO, &clientTimeout, sizeof(clientTimeout));

        // Handle connection in a detached thread to avoid SSE blocking the accept loop
        std::thread([this, clientSocket]() {
            handleConnection(clientSocket);
            close(clientSocket);
        }).detach();
    }
}

void IntrospectionHttpServer::handleConnection(int clientSocket) {
    HttpRequest request = parseRequest(clientSocket);
    if (request.method.empty()) return; // parse failed

    routeRequest(clientSocket, request);
}

IntrospectionHttpServer::HttpRequest IntrospectionHttpServer::parseRequest(int clientSocket) {
    HttpRequest request;

    // Read up to 64KB (more than enough for dashboard requests)
    constexpr size_t kMaxRequestSize = 65536;
    std::string rawData;
    rawData.resize(kMaxRequestSize);

    ssize_t bytesRead = recv(clientSocket, &rawData[0], kMaxRequestSize - 1, 0);
    if (bytesRead <= 0) return request;
    rawData.resize(static_cast<size_t>(bytesRead));

    // Parse request line: "GET /path?query HTTP/1.1\r\n"
    size_t lineEnd = rawData.find("\r\n");
    if (lineEnd == std::string::npos) return request;

    std::string requestLine = rawData.substr(0, lineEnd);

    // Split request line into method, URI, version
    size_t firstSpace = requestLine.find(' ');
    if (firstSpace == std::string::npos) return request;
    request.method = requestLine.substr(0, firstSpace);

    size_t secondSpace = requestLine.find(' ', firstSpace + 1);
    if (secondSpace == std::string::npos) return request;
    std::string uri = requestLine.substr(firstSpace + 1, secondSpace - firstSpace - 1);

    // Split URI into path and query
    size_t questionMark = uri.find('?');
    if (questionMark != std::string::npos) {
        request.path = uri.substr(0, questionMark);
        request.query = uri.substr(questionMark + 1);
    } else {
        request.path = uri;
    }

    // Find Content-Length for POST body
    size_t headerEnd = rawData.find("\r\n\r\n");
    if (headerEnd != std::string::npos) {
        std::string headers = rawData.substr(lineEnd + 2, headerEnd - lineEnd - 2);

        // Parse Content-Length
        std::string contentLengthKey = "Content-Length: ";
        size_t contentLengthPos = headers.find(contentLengthKey);
        if (contentLengthPos != std::string::npos) {
            size_t valueStart = contentLengthPos + contentLengthKey.size();
            size_t valueEnd = headers.find("\r\n", valueStart);
            if (valueEnd == std::string::npos) valueEnd = headers.size();
            std::string contentLengthStr = headers.substr(valueStart, valueEnd - valueStart);
            size_t contentLength = std::stoul(contentLengthStr);

            size_t bodyStart = headerEnd + 4;
            if (bodyStart < rawData.size()) {
                request.body = rawData.substr(bodyStart,
                    std::min(contentLength, rawData.size() - bodyStart));
            }
        }
    }

    return request;
}

void IntrospectionHttpServer::routeRequest(int clientSocket, const HttpRequest& request) {
    const std::string& path = request.path;
    const std::string& method = request.method;

    // Static resources
    if (method == "GET" && (path == "/" || path == "/index.html")) {
        handleDashboardPage(clientSocket);
        return;
    }
    if (method == "GET" && path == "/static/dashboard.css") {
        handleStaticCss(clientSocket);
        return;
    }
    if (method == "GET" && path == "/static/dashboard.js") {
        handleStaticJs(clientSocket);
        return;
    }

    // API routes
    if (method == "GET" && path == "/api/v1/overview") {
        handleApiOverview(clientSocket);
        return;
    }
    if (method == "GET" && path == "/api/v1/topology") {
        handleApiTopology(clientSocket);
        return;
    }
    if (method == "GET" && path == "/api/v1/traces") {
        handleApiTraces(clientSocket, request.query);
        return;
    }
    if (method == "GET" && path.find("/api/v1/traces/") == 0) {
        std::string traceId = extractPathParam(path, "/api/v1/traces/");
        handleApiTraceDetail(clientSocket, traceId);
        return;
    }
    if (method == "GET" && path == "/api/v1/metrics") {
        handleApiMetrics(clientSocket);
        return;
    }
    if (method == "GET" && path == "/api/v1/memory") {
        handleApiMemory(clientSocket);
        return;
    }
    if (method == "GET" && path == "/api/v1/dataflow") {
        handleApiDataFlow(clientSocket);
        return;
    }
    if (method == "GET" && path == "/api/v1/events") {
        handleApiEvents(clientSocket);
        return;
    }
    if (method == "POST" && path == "/api/v1/config/tracing") {
        handleApiConfigTracing(clientSocket, request.body);
        return;
    }
    if ((method == "POST" || method == "GET") && path == "/api/v1/simulate") {
        handleApiSimulate(clientSocket, request.body);
        return;
    }

    sendNotFound(clientSocket);
}

// ============================================================
// API Handlers
// ============================================================

void IntrospectionHttpServer::handleDashboardPage(int clientSocket) {
    sendHtmlResponse(clientSocket, 200, getEmbeddedDashboardHtml());
}

void IntrospectionHttpServer::handleStaticCss(int clientSocket) {
    sendCssResponse(clientSocket, getEmbeddedDashboardCss());
}

void IntrospectionHttpServer::handleStaticJs(int clientSocket) {
    sendJsResponse(clientSocket, getEmbeddedDashboardJs());
}

void IntrospectionHttpServer::handleApiOverview(int clientSocket) {
    sendJsonResponse(clientSocket, 200, introspector_->getSystemOverviewJson());
}

void IntrospectionHttpServer::handleApiTopology(int clientSocket) {
    sendJsonResponse(clientSocket, 200, introspector_->getModuleTopologyJson());
}

void IntrospectionHttpServer::handleApiTraces(int clientSocket, const std::string& query) {
    std::string countStr = getQueryParam(query, "count", "50");
    int32_t count = 50;
    try { count = std::stoi(countStr); } catch (...) {}
    if (count < 1) count = 1;
    if (count > 200) count = 200;

    sendJsonResponse(clientSocket, 200, introspector_->getRecentTracesJson(count));
}

void IntrospectionHttpServer::handleApiTraceDetail(int clientSocket,
                                                     const std::string& traceId) {
    std::string json = introspector_->getTraceDetailJson(traceId);
    // Check if it's a 404 response
    if (json.find("\"error_code\":404") != std::string::npos) {
        sendJsonResponse(clientSocket, 404, json);
    } else {
        sendJsonResponse(clientSocket, 200, json);
    }
}

void IntrospectionHttpServer::handleApiMetrics(int clientSocket) {
    sendJsonResponse(clientSocket, 200, introspector_->getPerformanceMetricsJson());
}

void IntrospectionHttpServer::handleApiMemory(int clientSocket) {
    sendJsonResponse(clientSocket, 200, introspector_->getMemoryStateJson());
}

void IntrospectionHttpServer::handleApiDataFlow(int clientSocket) {
    sendJsonResponse(clientSocket, 200, introspector_->getDataFlowAnimationJson());
}

void IntrospectionHttpServer::handleApiEvents(int clientSocket) {
    // SSE (Server-Sent Events) endpoint
    // Send headers for SSE
    std::string headers =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/event-stream\r\n"
        "Cache-Control: no-cache\r\n"
        "Connection: keep-alive\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "\r\n";

    // On macOS, set SO_NOSIGPIPE to prevent SIGPIPE on broken SSE connections
#ifdef __APPLE__
    int nosigpipe = 1;
    setsockopt(clientSocket, SOL_SOCKET, SO_NOSIGPIPE, &nosigpipe, sizeof(nosigpipe));
#endif

    ssize_t sent = send(clientSocket, headers.c_str(), headers.size(), 0);
    if (sent < 0) return;

    // Register as SSE subscriber
    int32_t subscriberId = introspector_->registerSubscriber();

    // Keep connection alive, polling for events
    while (running_.load(std::memory_order_relaxed)) {
        auto events = introspector_->pollEvents(subscriberId);
        for (const auto& event : events) {
            ssize_t eventSent = send(clientSocket, event.c_str(), event.size(), MSG_NOSIGNAL);
            if (eventSent < 0) {
                // Client disconnected
                introspector_->unregisterSubscriber(subscriberId);
                return;
            }
        }

        // Send heartbeat comment every iteration to detect disconnects
        std::string heartbeat = ": heartbeat\n\n";
        ssize_t heartbeatSent = send(clientSocket, heartbeat.c_str(), heartbeat.size(), MSG_NOSIGNAL);
        if (heartbeatSent < 0) {
            introspector_->unregisterSubscriber(subscriberId);
            return;
        }

        // Sleep 2 seconds between polls
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }

    introspector_->unregisterSubscriber(subscriberId);
}

void IntrospectionHttpServer::handleApiSimulate(int clientSocket,
                                                  const std::string& body) {
    // Determine simulation type from body
    // Supported: {"type":"process_context","uco_json":{...}}
    //            {"type":"retrieve_memory","query":"...","user_id":"..."}
    //            {} or empty → default process_context with sample UCO

    std::string simulationType = "process_context";
    std::string ucoJson;
    std::string query;
    std::string userId;

    // Simple JSON field extraction (no external JSON library)
    if (body.find("\"type\"") != std::string::npos) {
        if (body.find("\"retrieve_memory\"") != std::string::npos) {
            simulationType = "retrieve_memory";
        }
    }

    if (simulationType == "retrieve_memory") {
        // Extract query field
        auto queryPos = body.find("\"query\"");
        if (queryPos != std::string::npos) {
            auto colonPos = body.find(':', queryPos);
            auto quoteStart = body.find('"', colonPos + 1);
            auto quoteEnd = body.find('"', quoteStart + 1);
            if (quoteStart != std::string::npos && quoteEnd != std::string::npos) {
                query = body.substr(quoteStart + 1, quoteEnd - quoteStart - 1);
            }
        }
        auto userIdPos = body.find("\"user_id\"");
        if (userIdPos != std::string::npos) {
            auto colonPos = body.find(':', userIdPos);
            auto quoteStart = body.find('"', colonPos + 1);
            auto quoteEnd = body.find('"', quoteStart + 1);
            if (quoteStart != std::string::npos && quoteEnd != std::string::npos) {
                userId = body.substr(quoteStart + 1, quoteEnd - quoteStart - 1);
            }
        }
        sendJsonResponse(clientSocket, 200,
                         introspector_->simulateRetrieveMemory(query, userId));
    } else {
        // Extract uco_json field if present (pass entire body as UCO if no wrapper)
        auto ucoPos = body.find("\"uco_json\"");
        if (ucoPos != std::string::npos) {
            auto colonPos = body.find(':', ucoPos);
            auto braceStart = body.find('{', colonPos + 1);
            if (braceStart != std::string::npos) {
                // Find matching closing brace
                int depth = 0;
                size_t braceEnd = braceStart;
                for (size_t i = braceStart; i < body.size(); ++i) {
                    if (body[i] == '{') depth++;
                    else if (body[i] == '}') {
                        depth--;
                        if (depth == 0) { braceEnd = i; break; }
                    }
                }
                ucoJson = body.substr(braceStart, braceEnd - braceStart + 1);
            }
        }
        sendJsonResponse(clientSocket, 200,
                         introspector_->simulateProcessContext(ucoJson));
    }
}

void IntrospectionHttpServer::handleApiConfigTracing(int clientSocket,
                                                       const std::string& body) {
    // Simple JSON parsing: look for "enabled": true/false
    bool enableTracing = true;
    if (body.find("\"enabled\":false") != std::string::npos ||
        body.find("\"enabled\": false") != std::string::npos) {
        enableTracing = false;
    }

    TraceCollector::instance().setEnabled(enableTracing);

    std::string responseJson = "{\"enabled\":" +
        std::string(enableTracing ? "true" : "false") + "}";
    sendJsonResponse(clientSocket, 200, responseJson);
}

// ============================================================
// Response Helpers
// ============================================================

void IntrospectionHttpServer::sendResponse(int clientSocket, int statusCode,
                                             const std::string& contentType,
                                             const std::string& body) {
    std::string statusText;
    switch (statusCode) {
        case 200: statusText = "OK"; break;
        case 404: statusText = "Not Found"; break;
        case 405: statusText = "Method Not Allowed"; break;
        default:  statusText = "Error"; break;
    }

    std::string response =
        "HTTP/1.1 " + std::to_string(statusCode) + " " + statusText + "\r\n"
        "Content-Type: " + contentType + "\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n"
        "Connection: close\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "\r\n" + body;

    send(clientSocket, response.c_str(), response.size(), 0);
}

void IntrospectionHttpServer::sendJsonResponse(int clientSocket, int statusCode,
                                                 const std::string& json) {
    sendResponse(clientSocket, statusCode, "application/json; charset=utf-8", json);
}

void IntrospectionHttpServer::sendHtmlResponse(int clientSocket, int statusCode,
                                                 const std::string& html) {
    sendResponse(clientSocket, statusCode, "text/html; charset=utf-8", html);
}

void IntrospectionHttpServer::sendCssResponse(int clientSocket, const std::string& css) {
    sendResponse(clientSocket, 200, "text/css; charset=utf-8", css);
}

void IntrospectionHttpServer::sendJsResponse(int clientSocket, const std::string& js) {
    sendResponse(clientSocket, 200, "application/javascript; charset=utf-8", js);
}

void IntrospectionHttpServer::sendNotFound(int clientSocket) {
    sendJsonResponse(clientSocket, 404, "{\"error\":\"Not Found\"}");
}

void IntrospectionHttpServer::sendMethodNotAllowed(int clientSocket) {
    sendJsonResponse(clientSocket, 405, "{\"error\":\"Method Not Allowed\"}");
}

std::string IntrospectionHttpServer::extractPathParam(const std::string& path,
                                                        const std::string& prefix) {
    if (path.size() <= prefix.size()) return "";
    return path.substr(prefix.size());
}

std::string IntrospectionHttpServer::getQueryParam(const std::string& query,
                                                     const std::string& paramName,
                                                     const std::string& defaultValue) {
    if (query.empty()) return defaultValue;

    std::string searchKey = paramName + "=";
    size_t keyPos = query.find(searchKey);
    if (keyPos == std::string::npos) return defaultValue;

    size_t valueStart = keyPos + searchKey.size();
    size_t valueEnd = query.find('&', valueStart);
    if (valueEnd == std::string::npos) valueEnd = query.size();

    return query.substr(valueStart, valueEnd - valueStart);
}

} // namespace neuromem
