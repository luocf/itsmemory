#include "platform/platform_adapter.h"

#include <cstdlib>
#include <cstdint>
#include <sys/stat.h>
#include <fstream>
#include <sstream>

#include "common/logger.h"
#include "oem/oem_adapter.h"

#ifndef NEUROMEM_JSON_STUB
#include <nlohmann/json.hpp>
#endif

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
    // legacy cockpit adapters remain available for bridge tests only
    return std::make_unique<CockpitBridgeAdapter>(OemAdapter::create(name));
}

ErrorCode DefaultRobotAdapter::initialize(const Config& config) {
    config_ = config;
    initialized_ = true;
    sessionId_ = "session_boot";
    state_.placeId = "home_living_room";
    state_.batteryPercent = 87.0f;
    state_.ambientTemperatureC = 23.0f;
    state_.humanCount = 1;
    state_.powerActive = false;
    state_.emergencyStop = false;
    state_.interactionMode = "idle";
    state_.homeId = "home_demo";
    state_.robotId = platformId_;

    if (const char* envPath = std::getenv("NEUROMEM_ROBOT_STATE_FILE")) {
        if (envPath[0] != '\0') {
            setStateFilePath(envPath);
            loadStateFromJsonFile(envPath);
        }
    }

    NM_LOG_INFO("DefaultRobotAdapter initialized (domain=robot, robot_id=%s)",
                platformId_.c_str());
    return ErrorCode::OK;
}

EmbodimentState DefaultRobotAdapter::readState() const {
    maybeReloadStateFile();
    EmbodimentState s = state_;
    s.powerActive = sessionActive_;
    if (s.interactionMode.empty() || s.interactionMode == "idle") {
        s.interactionMode = sessionActive_ ? "assisting" : "idle";
    }
    if (s.robotId.empty()) {
        s.robotId = platformId_;
    }
    return s;
}

bool DefaultRobotAdapter::isSessionActive() const { return sessionActive_; }

std::string DefaultRobotAdapter::getPlatformId() const {
    return platformId_;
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
    state_.powerActive = true;
    if (state_.interactionMode == "idle") {
        state_.interactionMode = "assisting";
    }
}

void DefaultRobotAdapter::endSession() {
    sessionActive_ = false;
    state_.powerActive = false;
    state_.interactionMode = "idle";
}

void DefaultRobotAdapter::setEmbodimentState(const EmbodimentState& state) {
    state_ = state;
    if (!state.robotId.empty()) {
        platformId_ = state.robotId;
    }
}

void DefaultRobotAdapter::setPlatformId(const std::string& robotId) {
    if (!robotId.empty()) {
        platformId_ = robotId;
        state_.robotId = robotId;
    }
}

void DefaultRobotAdapter::setCurrentUserId(const UserId& userId) {
    if (!userId.empty()) {
        userId_ = userId;
    }
}


bool DefaultRobotAdapter::mergeEmbodimentJsonObject(const std::string& jsonText) const {
#ifndef NEUROMEM_JSON_STUB
    try {
        const nlohmann::json doc = nlohmann::json::parse(jsonText);
        if (!doc.is_object()) return false;
        EmbodimentState s = state_;
        if (doc.contains("place_id") && doc["place_id"].is_string()) {
            s.placeId = doc["place_id"].get<std::string>();
        }
        if (doc.contains("battery_pct") && doc["battery_pct"].is_number()) {
            s.batteryPercent = doc["battery_pct"].get<float>();
        }
        if (doc.contains("ambient_c") && doc["ambient_c"].is_number()) {
            s.ambientTemperatureC = doc["ambient_c"].get<float>();
        }
        if (doc.contains("human_count") && doc["human_count"].is_number_integer()) {
            s.humanCount = doc["human_count"].get<int32_t>();
        }
        if (doc.contains("mode") && doc["mode"].is_string()) {
            s.interactionMode = doc["mode"].get<std::string>();
        }
        if (doc.contains("home_id") && doc["home_id"].is_string()) {
            s.homeId = doc["home_id"].get<std::string>();
        }
        if (doc.contains("robot_id") && doc["robot_id"].is_string()) {
            s.robotId = doc["robot_id"].get<std::string>();
            platformId_ = s.robotId;
        }
        if (doc.contains("emergency_stop") && doc["emergency_stop"].is_boolean()) {
            s.emergencyStop = doc["emergency_stop"].get<bool>();
        }
        if (doc.contains("stress_proxy") && doc["stress_proxy"].is_number()) {
            s.stressProxy = doc["stress_proxy"].get<float>();
        }
        if (doc.contains("user_id") && doc["user_id"].is_string()) {
            const auto uid = doc["user_id"].get<std::string>();
            if (!uid.empty()) userId_ = uid;
        }
        state_ = s;
        return true;
    } catch (const std::exception& ex) {
        NM_LOG_WARN("Robot state JSON parse failed: %s", ex.what());
        return false;
    }
#else
    (void)jsonText;
    return false;
#endif
}

bool DefaultRobotAdapter::loadStateFromJsonFile(const std::string& path) const {
#ifndef NEUROMEM_JSON_STUB
    std::ifstream in(path);
    if (!in.is_open()) {
        NM_LOG_WARN("Robot state file missing: %s", path.c_str());
        return false;
    }
    try {
        std::stringstream buf;
        buf << in.rdbuf();
        if (!mergeEmbodimentJsonObject(buf.str())) return false;
        if (path == stateFilePath_ || stateFilePath_.empty()) {
            struct stat st {};
            if (::stat(path.c_str(), &st) == 0) {
                stateFileMtimeSec_ = static_cast<int64_t>(st.st_mtime);
                if (stateFilePath_.empty()) stateFilePath_ = path;
            }
        }
        NM_LOG_INFO("Loaded robot embodiment state from %s (place=%s battery=%.1f)",
                    path.c_str(), state_.placeId.c_str(), state_.batteryPercent);
        return true;
    } catch (const std::exception& ex) {
        NM_LOG_WARN("Robot state JSON parse failed: %s", ex.what());
        return false;
    }
#else
    (void)path;
    return false;
#endif
}


bool DefaultRobotAdapter::applyEmbodimentState(const EmbodimentState& state) {
    setEmbodimentState(state);
    return true;
}

bool DefaultRobotAdapter::applyEmbodimentStateJson(const std::string& json) {
    if (json.empty()) return false;
    const bool ok = mergeEmbodimentJsonObject(json);
    if (ok) {
        NM_LOG_INFO("Applied robot embodiment JSON (place=%s battery=%.1f)",
                    state_.placeId.c_str(), state_.batteryPercent);
    }
    return ok;
}

bool DefaultRobotAdapter::beginSession(const TripChainId& sessionId) {
    startSession(sessionId);
    return true;
}

void DefaultRobotAdapter::setStateFilePath(const std::string& path) {
    stateFilePath_ = path;
    stateFileMtimeSec_ = -1;
}

void DefaultRobotAdapter::maybeReloadStateFile() const {
    if (stateFilePath_.empty()) return;
    struct stat st {};
    if (::stat(stateFilePath_.c_str(), &st) != 0) return;
    const int64_t mtime = static_cast<int64_t>(st.st_mtime);
    if (mtime == stateFileMtimeSec_) return;
    if (loadStateFromJsonFile(stateFilePath_)) {
        stateFileMtimeSec_ = mtime;
    }
}

} // namespace neuromem
