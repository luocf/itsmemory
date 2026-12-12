#pragma once

#include <memory>
#include <string>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Domain-neutral embodiment state (robot or cockpit-mapped).
struct EmbodimentState {
    std::string placeId;           // room / semantic place (maps from geo_cluster)
    float batteryPercent = 100.0f;
    float ambientTemperatureC = 22.0f;
    int32_t humanCount = 1;
    bool powerActive = true;       // ignition / undocked / mission active
    bool emergencyStop = false;
    std::string interactionMode = "idle";  // idle | assisting | navigating | charging
    float stressProxy = 0.0f;      // optional operator stress / load
};

// Platform hooks: session lifecycle, identity, storage paths, diagnostics.
// Cockpit OemAdapter remains; robot uses DefaultRobotAdapter.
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

    // domain: "robot" | "cockpit" | adapter-specific names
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

private:
    Config config_;
    bool initialized_ = false;
    bool sessionActive_ = false;
    TripChainId sessionId_;
    UserId userId_ = "robot_user";
};

} // namespace neuromem
