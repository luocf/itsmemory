#pragma once

#include <memory>
#include <string>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Domain-neutral embodiment state (robot-first on this branch).
struct EmbodimentState {
    std::string placeId;           // room / semantic place
    float batteryPercent = 100.0f;
    float ambientTemperatureC = 22.0f;
    int32_t humanCount = 1;
    bool powerActive = true;       // undocked / mission active
    bool emergencyStop = false;
    std::string interactionMode = "idle";  // idle | assisting | navigating | charging
    float stressProxy = 0.0f;      // optional operator stress / load
    std::string homeId;
    std::string robotId;
};

// Platform hooks: session lifecycle, identity, storage paths, diagnostics.
class PlatformAdapter {
public:
    virtual ~PlatformAdapter() = default;

    virtual ErrorCode initialize(const Config& config) = 0;

    virtual EmbodimentState readState() const = 0;
    virtual bool isSessionActive() const = 0;

    virtual std::string getPlatformId() const = 0;
    virtual UserId getCurrentUserId() const = 0;
    // Session / mission id — stored in trip_chain_id during compatibility window.
    virtual TripChainId getCurrentSessionId() const = 0;

    virtual std::string getDataDirectory() const = 0;
    virtual std::string getKeyStoragePath() const = 0;

    virtual void reportFault(int32_t code, int32_t severity,
                             const std::string& message) = 0;

    // Live injection from middleware / gRPC (default: unsupported).
    virtual bool applyEmbodimentState(const EmbodimentState& state) {
        (void)state;
        return false;
    }
    virtual bool applyEmbodimentStateJson(const std::string& json) {
        (void)json;
        return false;
    }
    virtual bool beginSession(const TripChainId& sessionId) {
        (void)sessionId;
        return false;
    }

    // domain: "robot" | legacy adapter names
    static std::unique_ptr<PlatformAdapter> create(const std::string& name);
};

class DefaultRobotAdapter : public PlatformAdapter {
public:
    ErrorCode initialize(const Config& config) override;
    EmbodimentState readState() const override;
    bool isSessionActive() const override;
    std::string getPlatformId() const override;
    UserId getCurrentUserId() const override;
    TripChainId getCurrentSessionId() const override;
    std::string getDataDirectory() const override;
    std::string getKeyStoragePath() const override;
    void reportFault(int32_t code, int32_t severity,
                     const std::string& message) override;

    void startSession(const TripChainId& sessionId);
    void endSession();

    bool applyEmbodimentState(const EmbodimentState& state) override;
    bool applyEmbodimentStateJson(const std::string& json) override;
    bool beginSession(const TripChainId& sessionId) override;

    // Inject live/sim state (tests, bridge from ROS/middleware).
    void setEmbodimentState(const EmbodimentState& state);
    void setPlatformId(const std::string& robotId);
    void setCurrentUserId(const UserId& userId);
    // Track a JSON state file; readState() hot-reloads when mtime changes.
    void setStateFilePath(const std::string& path);
    // Load JSON: {place_id,battery_pct,human_count,mode,home_id,robot_id,emergency_stop,user_id,stress_proxy}
    bool loadStateFromJsonFile(const std::string& path) const;

private:
    void maybeReloadStateFile() const;
    bool mergeEmbodimentJsonObject(const std::string& jsonText) const;

    Config config_;
    bool initialized_ = false;
    bool sessionActive_ = false;
    TripChainId sessionId_;
    mutable UserId userId_ = "robot_user";
    mutable std::string platformId_ = "robot_sim_01";
    mutable EmbodimentState state_{};
    // Hot-reload path (typically from NEUROMEM_ROBOT_STATE_FILE).
    mutable std::string stateFilePath_;
    mutable int64_t stateFileMtimeSec_ = -1;
};

} // namespace neuromem
