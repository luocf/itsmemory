#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <thread>

#include "common/config.h"
#include "service/neuromem_service.h"

#ifdef NEUROMEM_HAS_GRPC
#include <grpcpp/grpcpp.h>
#include "neuromem.grpc.pb.h"
#endif

namespace neuromem {

#ifdef NEUROMEM_HAS_GRPC
// Real gRPC service implementation that delegates to NeuroMemService.
// The proto-generated service class is ::neuromem::NeuroMemGrpcService (from neuromem.proto),
// which avoids conflict with our C++ class neuromem::NeuroMemService.
class NeuroMemGrpcServiceImpl final : public ::neuromem::NeuroMemGrpcService::Service {
public:
    // Takes our C++ NeuroMemService (not the proto-generated one)
    explicit NeuroMemGrpcServiceImpl(std::shared_ptr<class NeuroMemService> service);

    grpc::Status ProcessContext(grpc::ServerContext* context,
                                 const ProcessContextRequest* request,
                                 ProcessContextResponse* response) override;

    grpc::Status RetrieveMemory(grpc::ServerContext* context,
                                 const RetrieveMemoryRequest* request,
                                 RetrieveMemoryResponse* response) override;

    grpc::Status ProvideFeedback(grpc::ServerContext* context,
                                  const ProvideFeedbackRequest* request,
                                  ProvideFeedbackResponse* response) override;

    grpc::Status GetMemorySummary(grpc::ServerContext* context,
                                   const GetMemorySummaryRequest* request,
                                   GetMemorySummaryResponse* response) override;

    grpc::Status ClearMemories(grpc::ServerContext* context,
                                const ClearMemoriesRequest* request,
                                ClearMemoriesResponse* response) override;

    grpc::Status ExportSnapshot(grpc::ServerContext* context,
                                 const ExportSnapshotRequest* request,
                                 ExportSnapshotResponse* response) override;

    grpc::Status GetSystemStatus(grpc::ServerContext* context,
                                  const GetSystemStatusRequest* request,
                                  GetSystemStatusResponse* response) override;

    grpc::Status GetDiagnostics(grpc::ServerContext* context,
                                 const GetDiagnosticsRequest* request,
                                 GetDiagnosticsResponse* response) override;

    grpc::Status RebuildIndexes(grpc::ServerContext* context,
                                 const RebuildIndexesRequest* request,
                                 RebuildIndexesResponse* response) override;

    grpc::Status OnSessionStart(grpc::ServerContext* context,
                                 const OnSessionStartRequest* request,
                                 OnSessionStartResponse* response) override;

    grpc::Status OnSessionEnd(grpc::ServerContext* context,
                               const OnSessionEndRequest* request,
                               OnSessionEndResponse* response) override;

    grpc::Status OnTripStart(grpc::ServerContext* context,
                              const OnTripStartRequest* request,
                              OnTripStartResponse* response) override;

    grpc::Status OnTripEnd(grpc::ServerContext* context,
                            const OnTripEndRequest* request,
                            OnTripEndResponse* response) override;

    grpc::Status UpdateEmbodimentState(grpc::ServerContext* context,
                                        const UpdateEmbodimentStateRequest* request,
                                        UpdateEmbodimentStateResponse* response) override;

    grpc::Status GetEmbodimentState(grpc::ServerContext* context,
                                     const GetEmbodimentStateRequest* request,
                                     GetEmbodimentStateResponse* response) override;

private:
    std::shared_ptr<class NeuroMemService> service_;
};
#endif // NEUROMEM_HAS_GRPC

// gRPC Server - hosts NeuroMemService as a gRPC endpoint
// When NEUROMEM_HAS_GRPC is defined, uses real grpc::Server with proto stubs.
// Otherwise, runs a stub loop for integration testing without gRPC dependency.
class GrpcServer {
public:
    explicit GrpcServer(const Config& config);
    ~GrpcServer();

    // Set the service implementation
    void setService(std::shared_ptr<NeuroMemService> service);

    // Start the gRPC server (blocking)
    ErrorCode start();

    // Start the gRPC server in background thread
    ErrorCode startAsync();

    // Stop the server
    void stop();

    // Check if server is running
    bool isRunning() const;

    // Get server address
    std::string getAddress() const;

private:
    const Config& config_;
    std::shared_ptr<NeuroMemService> service_;
    std::atomic<bool> running_{false};
    std::thread serverThread_;
    std::string address_;

#ifdef NEUROMEM_HAS_GRPC
    std::unique_ptr<NeuroMemGrpcServiceImpl> grpcServiceImpl_;
    std::unique_ptr<grpc::Server> server_;
#endif
};

} // namespace neuromem
