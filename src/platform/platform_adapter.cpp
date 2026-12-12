#include "platform/platform_adapter.h"

#include "common/logger.h"
#include "oem/oem_adapter.h"

namespace neuromem {

namespace {

class CockpitBridgeAdapter : public PlatformAdapter {
public:
    explicit CockpitBridgeAdapter(std::unique_ptr<OemAdapter> oem) : oem_(std::move(oem)) {}

    ErrorCode initialize(const Config& config) override {
        return oem_->initialize(config);
    }

    EmbodimentState readState() const override {
        const auto v = oem_->readVehicleSignals();
        EmbodimentState s;
        s.placeId = v.geoCluster;
        s.ambientTemperatureC = v.cabinTemperatureCelsius;
        s.humanCount = v.passengerCount;
        s.powerActive = v.ignitionOn;
        s.stressProxy = v.stressLevel;
        s.interactionMode = v.ignitionOn ? "driving" : "parked";
        return s;
    }

    bool isSessionActive() const override { return oem_->isIgnitionOn(); }
    std::string getPlatformId() const override { return oem_->getVehicleId(); }
    UserId getCurrentUserId() const override { return oem_->getCurrentUserId(); }
    TripChainId getCurrentSessionId() const override { return oem_->getCurrentTripId(); }
    std::string getDataDirectory() const override { return oem_->getDataDirectory(); }
    std::string getKeyStoragePath() const override { return oem_->getKeyStoragePath(); }

    void reportFault(int32_t code, int32_t severity, const std::string& message) override {
        oem_->reportDtc(code, severity, message);
    }

private:
    std::unique_ptr<OemAdapter> oem_;
};

} // namespace

std::unique_ptr<PlatformAdapter> PlatformAdapter::create(const std::string& name) {
    if (name == "robot" || name == "default_robot") {
        return std::make_unique<DefaultRobotAdapter>();
    }
    // cockpit / default / sa8650p → bridge existing OemAdapter
    return std::make_unique<CockpitBridgeAdapter>(OemAdapter::create(name));
}

ErrorCode DefaultRobotAdapter::initialize(const Config& config) {
    config_ = config;
    initialized_ = true;
    sessionId_ = "session_boot";
    NM_LOG_INFO("DefaultRobotAdapter initialized (domain=robot)");
    return ErrorCode::OK;
}

EmbodimentState DefaultRobotAdapter::readState() const {
    EmbodimentState s;
    s.placeId = "home_living_room";
    s.batteryPercent = 87.0f;
    s.ambientTemperatureC = 23.0f;
    s.humanCount = 1;
    s.powerActive = sessionActive_;
    s.emergencyStop = false;
    s.interactionMode = sessionActive_ ? "assisting" : "idle";
    return s;
}

bool DefaultRobotAdapter::isSessionActive() const { return sessionActive_; }

std::string DefaultRobotAdapter::getPlatformId() const {
    return "robot_sim_01";
}

UserId DefaultRobotAdapter::getCurrentUserId() const { return userId_; }

TripChainId DefaultRobotAdapter::getCurrentSessionId() const {
    return sessionId_.empty() ? "session_idle" : sessionId_;
}

std::string DefaultRobotAdapter::getDataDirectory() const {
    return config_.general.dataDir.empty() ? getDefaultDataDir() : config_.general.dataDir;
}

std::string DefaultRobotAdapter::getKeyStoragePath() const {
    return getDataDirectory() + "/keys";
}

void DefaultRobotAdapter::reportFault(int32_t code, int32_t severity,
                                      const std::string& message) {
    NM_LOG_WARN("Robot fault code=%d severity=%d msg=%s", code, severity, message.c_str());
}

void DefaultRobotAdapter::startSession(const TripChainId& sessionId) {
    sessionId_ = sessionId.empty() ? "session_anon" : sessionId;
    sessionActive_ = true;
}

void DefaultRobotAdapter::endSession() {
    sessionActive_ = false;
}

} // namespace neuromem
