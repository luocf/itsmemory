#pragma once

#include <cmath>
#include <string>

#include <nlohmann/json.hpp>

#include "core/perceptual_cache/uco_validator.h"
#include "platform/platform_adapter.h"

namespace neuromem {

// Fill missing RCO / UCO fields from injectable PlatformAdapter embodiment state.
// Only applies in robot domain; never overwrites non-default client-provided values.
inline void enrichRcoFromPlatform(UnifiedContextObject& uco, PlatformAdapter* adapter,
                                  const std::string& domainName) {
    if (!adapter) return;
    const bool oemRobot =
        uco.oemExtensions.find("\"domain\":\"robot\"") != std::string::npos ||
        uco.oemExtensions.find("\"domain\": \"robot\"") != std::string::npos;
    const bool robot =
        domainName == "robot" || oemRobot || uco.schemaVersion.rfind("robot", 0) == 0;
    if (!robot) return;

    const EmbodimentState st = adapter->readState();

    if (uco.tripChainId.empty()) {
        const auto sid = adapter->getCurrentSessionId();
        if (!sid.empty() && sid != "session_idle") {
            uco.tripChainId = sid;
        }
    }
    if (uco.userId.empty()) {
        const auto uid = adapter->getCurrentUserId();
        if (!uid.empty()) uco.userId = uid;
    }
    if (uco.geoCluster.empty() && !st.placeId.empty()) {
        uco.geoCluster = st.placeId;
    }
    // Fill embodiment defaults only when still at UCO defaults.
    if (uco.batterySocPercent >= 99.5f && st.batteryPercent < 99.5f) {
        uco.batterySocPercent = st.batteryPercent;
    }
    if (std::abs(uco.cabinTemperatureCelsius - 22.0f) < 0.01f &&
        std::abs(st.ambientTemperatureC - 22.0f) >= 0.01f) {
        uco.cabinTemperatureCelsius = st.ambientTemperatureC;
    }
    if (uco.passengers.empty() && st.humanCount > 0) {
        for (int i = 0; i < st.humanCount; ++i) {
            uco.passengers.push_back("human_" + std::to_string(i + 1));
        }
    }
    if (uco.currentApp.empty() && !st.interactionMode.empty()) {
        uco.currentApp = st.interactionMode;
    }
    if (st.emergencyStop && uco.stressLevel < 1.0f) {
        uco.stressLevel = 1.0f;
    }
    if (st.stressProxy > uco.stressLevel) {
        uco.stressLevel = st.stressProxy;
    }

    nlohmann::json oem = nlohmann::json::object();
    if (!uco.oemExtensions.empty()) {
        try {
            oem = nlohmann::json::parse(uco.oemExtensions);
            if (!oem.is_object()) oem = nlohmann::json::object();
        } catch (...) {
            oem = nlohmann::json::object();
        }
    }
    bool changed = false;
    if (!oem.contains("domain")) {
        oem["domain"] = "robot";
        changed = true;
    }
    if ((!oem.contains("home_id") || oem["home_id"].empty()) && !st.homeId.empty()) {
        oem["home_id"] = st.homeId;
        changed = true;
    }
    if (!oem.contains("robot_id") || oem["robot_id"].empty()) {
        const std::string rid = !st.robotId.empty() ? st.robotId : adapter->getPlatformId();
        if (!rid.empty()) {
            oem["robot_id"] = rid;
            changed = true;
        }
    }
    if (changed) {
        uco.oemExtensions = oem.dump();
    }
}

} // namespace neuromem
