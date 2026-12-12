#include "grpc_server.h"

#include <sstream>
#include <variant>

#include "common/logger.h"

namespace neuromem {

// ============================================================
// GrpcServer lifecycle (shared between real gRPC and stub mode)
// ============================================================

GrpcServer::GrpcServer(const Config& config) : config_(config) {
    std::ostringstream addr;
    addr << "0.0.0.0:" << config_.general.servicePort;
    address_ = addr.str();
}

GrpcServer::~GrpcServer() {
    stop();
}

void GrpcServer::setService(std::shared_ptr<NeuroMemService> service) {
    service_ = std::move(service);
}

bool GrpcServer::isRunning() const {
    return running_.load();
}

std::string GrpcServer::getAddress() const {
    return address_;
}

// ============================================================
// Real gRPC implementation (NEUROMEM_HAS_GRPC=1)
// ============================================================
#ifdef NEUROMEM_HAS_GRPC

// Helper: convert ActionValue variant to string for proto
static std::string actionValueToString(const ActionValue& value) {
    if (std::holds_alternative<int32_t>(value)) {
        return std::to_string(std::get<int32_t>(value));
    }
    if (std::holds_alternative<float>(value)) {
        return std::to_string(std::get<float>(value));
    }
    if (std::holds_alternative<std::string>(value)) {
        return std::get<std::string>(value);
    }
    if (std::holds_alternative<bool>(value)) {
        return std::get<bool>(value) ? "true" : "false";
    }
    return "";
}

// Helper: convert MemorySourceType to string
static std::string sourceTypeToString(MemorySourceType type) {
    switch (type) {
        case MemorySourceType::EMU: return "EMU";
        case MemorySourceType::SMK: return "SMK";
        case MemorySourceType::SKILL_PROTOTYPE: return "SKILL_PROTOTYPE";
        case MemorySourceType::SEMANTIC: return "SEMANTIC";
    }
    return "EMU";
}

NeuroMemGrpcServiceImpl::NeuroMemGrpcServiceImpl(
    std::shared_ptr<class NeuroMemService> service)
    : service_(std::move(service)) {}

grpc::Status NeuroMemGrpcServiceImpl::ProcessContext(
    grpc::ServerContext* context,
    const ProcessContextRequest* request,
    ProcessContextResponse* response) {

    (void)context;
    NM_LOG_DEBUG("gRPC ProcessContext received (uco_json size=%zu)", request->uco_json().size());
    auto result = service_->processContext(request->uco_json());

    response->set_error_code(static_cast<int32_t>(result.errorCode));
    response->set_error_message(result.errorMessage);
    response->set_emu_id(result.emuId);
    response->set_processing_time_ms(result.processingTimeMs);
    response->set_decision_path(result.decisionPath);

    auto* action = response->mutable_suggested_action();
    action->set_action_type(result.suggestedAction.actionType);
    action->set_action_value(actionValueToString(result.suggestedAction.value));
    action->set_confidence(result.suggestedAction.confidence);
    action->set_explanation(result.suggestedAction.explanation);
    action->set_source_reference(result.suggestedAction.sourceReference);
    action->set_retrieval_latency_ms(
        static_cast<float>(result.suggestedAction.retrievalLatency.count()));
    action->set_context_tokens_used(
        static_cast<int32_t>(result.suggestedAction.contextTokensUsed));

    for (const auto& evidence : result.suggestedAction.evidenceChain) {
        auto* entry = action->add_evidence_chain();
        entry->set_source_id(evidence.sourceId);
        entry->set_source_type(sourceTypeToString(evidence.sourceType));
        entry->set_support_count(evidence.supportCount);
        entry->set_trust_score(evidence.trustScore);
    }

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::RetrieveMemory(
    grpc::ServerContext* context,
    const RetrieveMemoryRequest* request,
    RetrieveMemoryResponse* response) {

    (void)context;
    NM_LOG_DEBUG("gRPC RetrieveMemory received (query='%s', user_id='%s')", 
                request->query().c_str(), request->user_id().c_str());
    auto result = service_->retrieveMemory(
        request->query(), request->user_id(),
        request->context_fingerprint(),
        request->max_results(), request->task_type());

    response->set_error_code(static_cast<int32_t>(result.errorCode));
    response->set_error_message(result.errorMessage);
    response->set_retrieval_time_ms(result.retrievalTimeMs);
    response->set_confidence(result.confidence);
    response->set_explanation(result.explanation);

    int32_t graphChannelHits = 0;
    for (const auto& item : result.results) {
        auto* resultProto = response->add_results();
        resultProto->set_memory_id(item.memoryId);
        resultProto->set_source_type(sourceTypeToString(item.sourceType));
        resultProto->set_score(item.score);
        resultProto->set_engram_strength(item.engramStrength);
        resultProto->set_snippet(item.snippet);
        resultProto->set_source_reference(item.sourceReference);
        resultProto->set_confidence(item.confidence);
        resultProto->set_explanation(item.explanation);
        resultProto->set_retrieval_channel(retrievalChannelToString(item.primaryChannel));
        resultProto->set_graph_score(item.graphScore);
        if (item.graphScore > 0.0f ||
            item.primaryChannel == RetrievalChannel::GRAPH_BOOST) {
            graphChannelHits++;
        }
    }
    response->set_graph_channel_hits(graphChannelHits);

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::ProvideFeedback(
    grpc::ServerContext* context,
    const ProvideFeedbackRequest* request,
    ProvideFeedbackResponse* response) {

    (void)context;
    auto result = service_->provideFeedback(
        request->emu_id(), request->feedback_type(),
        request->modified_value(), request->user_id());

    response->set_error_code(static_cast<int32_t>(result.errorCode));
    response->set_error_message(result.errorMessage);
    response->set_new_strength(result.newStrength);
    response->set_new_state(result.newState);

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::GetMemorySummary(
    grpc::ServerContext* context,
    const GetMemorySummaryRequest* request,
    GetMemorySummaryResponse* response) {

    (void)context;
    auto result = service_->getMemorySummary(request->user_id());

    response->set_error_code(static_cast<int32_t>(result.errorCode));
    response->set_total_emu_count(result.totalEmuCount);
    response->set_total_smk_count(result.totalSmkCount);
    response->set_total_skill_count(result.totalSkillCount);
    response->set_working_memory_context(result.workingMemoryContext);

    // Map user profile summary
    auto* profileSummary = response->mutable_profile_summary();
    profileSummary->set_preference_count(result.profilePreferenceCount);
    profileSummary->set_relationship_count(result.profileRelationshipCount);
    profileSummary->set_habit_count(result.profileHabitCount);
    profileSummary->set_primary_driver_pattern(result.primaryDriverPattern);

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::ClearMemories(
    grpc::ServerContext* context,
    const ClearMemoriesRequest* request,
    ClearMemoriesResponse* response) {

    (void)context;
    NM_LOG_INFO("gRPC ClearMemories (user='%s', scope='%s')", 
               request->user_id().c_str(), request->clear_scope().c_str());
    std::vector<std::string> memoryIds(
        request->memory_ids().begin(), request->memory_ids().end());

    auto result = service_->clearMemories(
        request->user_id(), request->clear_scope(), memoryIds);

    response->set_error_code(static_cast<int32_t>(result.errorCode));
    response->set_emus_deleted(result.emusDeleted);
    response->set_smks_deleted(result.smksDeleted);
    response->set_skills_deleted(result.skillsDeleted);

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::ExportSnapshot(
    grpc::ServerContext* context,
    const ExportSnapshotRequest* request,
    ExportSnapshotResponse* response) {

    (void)context;
    auto exportData = service_->exportSnapshot(
        request->user_id(), request->anonymize());

    response->set_error_code(0);
    response->set_export_data(exportData);
    response->set_export_size_bytes(static_cast<int64_t>(exportData.size()));

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::GetSystemStatus(
    grpc::ServerContext* context,
    const GetSystemStatusRequest* request,
    GetSystemStatusResponse* response) {

    (void)context;
    (void)request;
    auto status = service_->getSystemStatus();

    response->set_error_code(0);
    response->set_healthy(status.healthy);
    response->set_ram_usage_bytes(status.ramUsageBytes);
    response->set_ram_limit_bytes(status.ramLimitBytes);
    response->set_cpu_usage_percent(status.cpuUsagePercent);
    response->set_total_emu_count(status.totalEmuCount);
    response->set_total_smk_count(status.totalSmkCount);
    response->set_total_skill_count(status.totalSkillCount);
    response->set_index_healthy(status.indexHealthy);
    response->set_encryption_healthy(status.encryptionHealthy);
    response->set_ready(status.ready);
    response->set_domain(status.domain);
    response->set_platform_adapter_bound(status.platformAdapterBound);
    response->set_build_version(status.buildVersion);

    auto* graphStatus = response->mutable_entity_graph();
    graphStatus->set_entity_count(status.graphEntityCount);
    graphStatus->set_edge_count(status.graphEdgeCount);
    graphStatus->set_mention_count(status.graphMentionCount);
    graphStatus->set_enabled(status.graphEnabled);

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::GetDiagnostics(
    grpc::ServerContext* context,
    const GetDiagnosticsRequest* request,
    GetDiagnosticsResponse* response) {

    (void)context;
    auto diagnostics = service_->getDiagnostics(request->include_resolved());

    response->set_error_code(0);
    for (const auto& diag : diagnostics) {
        auto* entry = response->add_diagnostics();
        entry->set_dtc_code(diag.dtcCode);
        entry->set_severity(diag.severity);
        entry->set_message(diag.message);
        entry->set_resolved(diag.resolved);
    }

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::RebuildIndexes(
    grpc::ServerContext* context,
    const RebuildIndexesRequest* request,
    RebuildIndexesResponse* response) {

    (void)context;
    auto result = service_->rebuildIndexes(request->index_type());

    response->set_error_code(static_cast<int32_t>(result));

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::OnSessionStart(
    grpc::ServerContext* context,
    const OnSessionStartRequest* request,
    OnSessionStartResponse* response) {

    (void)context;
    NM_LOG_INFO("gRPC OnSessionStart (session='%s', user='%s', home='%s', robot='%s')",
                request->session_id().c_str(), request->user_id().c_str(),
                request->home_id().c_str(), request->robot_id().c_str());
    // Internal storage still uses trip flusher keyed by session_id.
    auto result = service_->onTripStart(request->session_id(), request->user_id());
    response->set_error_code(static_cast<int32_t>(result));
    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::OnSessionEnd(
    grpc::ServerContext* context,
    const OnSessionEndRequest* request,
    OnSessionEndResponse* response) {

    (void)context;
    NM_LOG_INFO("gRPC OnSessionEnd (session='%s', user='%s')",
                request->session_id().c_str(), request->user_id().c_str());
    auto result = service_->onTripEnd(request->session_id(), request->user_id());
    response->set_error_code(static_cast<int32_t>(result.errorCode));
    response->set_emus_flushed(result.emusFlushed);
    response->set_flush_time_ms(result.flushTimeMs);
    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::OnTripStart(
    grpc::ServerContext* context,
    const OnTripStartRequest* request,
    OnTripStartResponse* response) {

    (void)context;
    NM_LOG_INFO("gRPC OnTripStart (legacy alias of OnSessionStart, id='%s', user='%s')",
               request->trip_chain_id().c_str(), request->user_id().c_str());
    auto result = service_->onTripStart(
        request->trip_chain_id(), request->user_id());

    response->set_error_code(static_cast<int32_t>(result));

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::OnTripEnd(
    grpc::ServerContext* context,
    const OnTripEndRequest* request,
    OnTripEndResponse* response) {

    (void)context;
    NM_LOG_INFO("gRPC OnTripEnd (legacy alias of OnSessionEnd, id='%s', user='%s')",
               request->trip_chain_id().c_str(), request->user_id().c_str());
    auto result = service_->onTripEnd(
        request->trip_chain_id(), request->user_id());

    response->set_error_code(static_cast<int32_t>(result.errorCode));
    response->set_emus_flushed(result.emusFlushed);
    response->set_flush_time_ms(result.flushTimeMs);

    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::UpdateEmbodimentState(
    grpc::ServerContext* context,
    const UpdateEmbodimentStateRequest* request,
    UpdateEmbodimentStateResponse* response) {

    (void)context;
    EmbodimentUpdateRequest req;
    if (request->has_place_id()) req.placeId = request->place_id();
    if (request->has_battery_pct()) req.batteryPercent = request->battery_pct();
    if (request->has_ambient_c()) req.ambientTemperatureC = request->ambient_c();
    if (request->has_human_count()) req.humanCount = request->human_count();
    if (request->has_mode()) req.mode = request->mode();
    if (request->has_home_id()) req.homeId = request->home_id();
    if (request->has_robot_id()) req.robotId = request->robot_id();
    if (request->has_emergency_stop()) req.emergencyStop = request->emergency_stop();
    if (request->has_stress_proxy()) req.stressProxy = request->stress_proxy();
    if (request->has_user_id()) req.userId = request->user_id();
    req.stateJson = request->state_json();
    req.startSession = request->start_session();
    req.sessionId = request->session_id();

    NM_LOG_INFO("gRPC UpdateEmbodimentState (json=%zu start_session=%d)",
                req.stateJson.size(), req.startSession ? 1 : 0);
    auto result = service_->updateEmbodimentState(req);
    response->set_error_code(static_cast<int32_t>(result.errorCode));
    response->set_error_message(result.errorMessage);
    response->set_place_id(result.placeId);
    response->set_battery_pct(result.batteryPercent);
    response->set_mode(result.mode);
    response->set_robot_id(result.robotId);
    response->set_session_active(result.sessionActive);
    response->set_session_id(result.sessionId);
    return grpc::Status::OK;
}

grpc::Status NeuroMemGrpcServiceImpl::GetEmbodimentState(
    grpc::ServerContext* context,
    const GetEmbodimentStateRequest* request,
    GetEmbodimentStateResponse* response) {

    (void)context;
    (void)request;
    auto result = service_->getEmbodimentState();
    response->set_error_code(static_cast<int32_t>(result.errorCode));
    response->set_error_message(result.errorMessage);
    response->set_place_id(result.placeId);
    response->set_battery_pct(result.batteryPercent);
    response->set_ambient_c(result.ambientTemperatureC);
    response->set_human_count(result.humanCount);
    response->set_mode(result.mode);
    response->set_home_id(result.homeId);
    response->set_robot_id(result.robotId);
    response->set_emergency_stop(result.emergencyStop);
    response->set_stress_proxy(result.stressProxy);
    response->set_user_id(result.userId);
    response->set_session_active(result.sessionActive);
    response->set_session_id(result.sessionId);
    return grpc::Status::OK;
}

ErrorCode GrpcServer::start() {
    if (!service_) {
        NM_LOG_ERROR("Cannot start gRPC server: no service set");
        return ErrorCode::INTERNAL_ERROR;
    }

    grpcServiceImpl_ = std::make_unique<NeuroMemGrpcServiceImpl>(service_);

    grpc::ServerBuilder builder;
    builder.AddListeningPort(address_, grpc::InsecureServerCredentials());
    builder.RegisterService(grpcServiceImpl_.get());

    // Set resource limits for SA8650P embedded deployment
    builder.SetMaxReceiveMessageSize(4 * 1024 * 1024);  // 4MB max request
    builder.SetMaxSendMessageSize(4 * 1024 * 1024);     // 4MB max response

    server_ = builder.BuildAndStart();
    if (!server_) {
        NM_LOG_ERROR("Failed to start gRPC server on %s", address_.c_str());
        return ErrorCode::INTERNAL_ERROR;
    }

    NM_LOG_INFO("gRPC server listening on %s (real gRPC mode)", address_.c_str());
    running_.store(true);

    // Block until shutdown is requested
    server_->Wait();

    running_.store(false);
    NM_LOG_INFO("gRPC server stopped");
    return ErrorCode::OK;
}

ErrorCode GrpcServer::startAsync() {
    if (!service_) {
        NM_LOG_ERROR("Cannot start gRPC server: no service set");
        return ErrorCode::INTERNAL_ERROR;
    }

    serverThread_ = std::thread([this]() {
        start();
    });

    // Wait for server to be ready
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    NM_LOG_INFO("gRPC server started asynchronously on %s (real gRPC mode)",
                address_.c_str());
    return ErrorCode::OK;
}

void GrpcServer::stop() {
    if (running_.load()) {
        if (server_) {
            server_->Shutdown();
        }
        if (serverThread_.joinable()) {
            serverThread_.join();
        }
        server_.reset();
        grpcServiceImpl_.reset();
        running_.store(false);
        NM_LOG_INFO("gRPC server stopped");
    }
}

// ============================================================
// Stub implementation (NEUROMEM_GRPC_STUB=1, no gRPC dependency)
// ============================================================
#else // !NEUROMEM_HAS_GRPC

ErrorCode GrpcServer::start() {
    if (!service_) {
        NM_LOG_ERROR("Cannot start gRPC server: no service set");
        return ErrorCode::INTERNAL_ERROR;
    }

    NM_LOG_INFO("Starting gRPC server on %s (stub mode — no real network listener)",
                address_.c_str());
    running_.store(true);

    // Stub mode: sleep loop for integration testing without gRPC dependency
    while (running_.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    NM_LOG_INFO("gRPC server stopped (stub mode)");
    return ErrorCode::OK;
}

ErrorCode GrpcServer::startAsync() {
    if (!service_) {
        NM_LOG_ERROR("Cannot start gRPC server: no service set");
        return ErrorCode::INTERNAL_ERROR;
    }

    serverThread_ = std::thread([this]() {
        start();
    });

    // Wait for server to be ready
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    NM_LOG_INFO("gRPC server started asynchronously on %s (stub mode)",
                address_.c_str());
    return ErrorCode::OK;
}

void GrpcServer::stop() {
    if (running_.load()) {
        running_.store(false);
        if (serverThread_.joinable()) {
            serverThread_.join();
        }
        NM_LOG_INFO("gRPC server stopped (stub mode)");
    }
}

#endif // NEUROMEM_HAS_GRPC

} // namespace neuromem
