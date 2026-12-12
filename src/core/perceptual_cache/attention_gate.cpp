#include "core/perceptual_cache/attention_gate.h"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_set>

#include "common/logger.h"

#ifndef NEUROMEM_JSON_STUB
#include <nlohmann/json.hpp>
#endif

namespace neuromem {

AttentionGate::AttentionGate(const Config& config) : config_(config) {
    initializeFieldMaps();
    std::string mapPath = config.domain.attentionMapPath;
    if (const char* envPath = std::getenv("NEUROMEM_ATTENTION_MAP")) {
        if (envPath[0] != '\0') {
            mapPath = envPath;
        }
    }
    if (!mapPath.empty()) {
        if (loadFieldMapOverlay(mapPath)) {
            NM_LOG_INFO("AttentionGate loaded overlay: %s", mapPath.c_str());
        } else {
            NM_LOG_WARN("AttentionGate failed to load overlay: %s", mapPath.c_str());
        }
    }
}

ParsedAction AttentionGate::parseActionName(const std::string& name) {
    if (name == "CLIMATE_ADJUST") return ParsedAction::CLIMATE_ADJUST;
    if (name == "MEDIA_CONTROL") return ParsedAction::MEDIA_CONTROL;
    if (name == "NAVIGATION") return ParsedAction::NAVIGATION;
    if (name == "SEAT_ADJUST") return ParsedAction::SEAT_ADJUST;
    if (name == "LIGHTING_ADJUST") return ParsedAction::LIGHTING_ADJUST;
    if (name == "WINDOW_CONTROL") return ParsedAction::WINDOW_CONTROL;
    if (name == "BLUETOOTH_EVENT") return ParsedAction::BLUETOOTH_EVENT;
    if (name == "CHILD_CARE") return ParsedAction::CHILD_CARE;
    if (name == "VOICE_COMMAND") return ParsedAction::VOICE_COMMAND;
    if (name == "SYSTEM_ALERT") return ParsedAction::SYSTEM_ALERT;
    if (name == "ITEM_PLACEMENT") return ParsedAction::ITEM_PLACEMENT;
    if (name == "TRIP_PLANNING") return ParsedAction::TRIP_PLANNING;
    // Robot action ids (pre-maps_to) fall through to UNKNOWN; overlay keys use maps_to names.
    return ParsedAction::UNKNOWN;
}

bool AttentionGate::loadFieldMapOverlay(const std::string& jsonPath) {
    std::ifstream in(jsonPath);
    if (!in.is_open()) {
        return false;
    }
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string content = buffer.str();
    if (content.empty()) {
        return false;
    }

#ifndef NEUROMEM_JSON_STUB
    try {
        const auto doc = nlohmann::json::parse(content);
        if (!doc.contains("task_fields") || !doc["task_fields"].is_object()) {
            return false;
        }
        for (auto it = doc["task_fields"].begin(); it != doc["task_fields"].end(); ++it) {
            const ParsedAction action = parseActionName(it.key());
            FieldSet fields;
            if (it.value().is_array()) {
                for (const auto& field : it.value()) {
                    if (field.is_string()) {
                        fields.insert(field.get<std::string>());
                    }
                }
            }
            if (!fields.empty()) {
                taskFieldMap_[action] = std::move(fields);
            }
        }
        overlayLoaded_ = true;
        return true;
    } catch (const std::exception& ex) {
        NM_LOG_WARN("AttentionGate overlay parse error: %s", ex.what());
        return false;
    }
#else
    (void)content;
    NM_LOG_WARN("AttentionGate overlay skipped (NEUROMEM_JSON_STUB)");
    return false;
#endif
}

void AttentionGate::initializeFieldMaps() {
    // Robot-only defaults (cabin-oriented maps removed as product defaults).
    taskFieldMap_[ParsedAction::NAVIGATION] = {
        "place_id", "map_id", "time_of_day", "day_of_week", "battery_pct"
    };
    taskFieldMap_[ParsedAction::ITEM_PLACEMENT] = {
        "place_id", "nearby_objects", "time_of_day", "human_count"
    };
    taskFieldMap_[ParsedAction::VOICE_COMMAND] = {
        "place_id", "time_of_day", "human_count", "nearby_objects"
    };
    taskFieldMap_[ParsedAction::SYSTEM_ALERT] = {
        "battery_pct", "place_id", "emergency_stop", "time_of_day"
    };
    // Remaining enum values share the robot default set so legacy maps_to still work.
    const std::unordered_set<std::string> robotDefault = {
        "place_id", "map_id", "time_of_day", "day_of_week",
        "battery_pct", "human_count", "nearby_objects", "light_level"
    };
    taskFieldMap_[ParsedAction::CLIMATE_ADJUST] = robotDefault;
    taskFieldMap_[ParsedAction::MEDIA_CONTROL] = robotDefault;
    taskFieldMap_[ParsedAction::SEAT_ADJUST] = robotDefault;
    taskFieldMap_[ParsedAction::LIGHTING_ADJUST] = robotDefault;
    taskFieldMap_[ParsedAction::WINDOW_CONTROL] = robotDefault;
    taskFieldMap_[ParsedAction::BLUETOOTH_EVENT] = robotDefault;
    taskFieldMap_[ParsedAction::CHILD_CARE] = robotDefault;
    taskFieldMap_[ParsedAction::TRIP_PLANNING] = robotDefault;
    taskFieldMap_[ParsedAction::UNKNOWN] = robotDefault;
}

bool AttentionGate::fieldRelevant(const FieldSet& fields, const char* robotKey,
                                  const char* legacyKey) {
    if (fields.count(robotKey)) {
        return true;
    }
    return legacyKey != nullptr && fields.count(legacyKey) > 0;
}

FilteredUco AttentionGate::filter(const UnifiedContextObject& uco) {
    FilteredUco filtered;

    filtered.contextId = uco.contextId;
    filtered.timestamp = uco.timestamp;
    filtered.tripChainId = uco.tripChainId;
    filtered.userId = uco.userId;
    filtered.parsedAction = uco.parsedAction;
    filtered.rawText = uco.rawText;
    filtered.intentConfidence = uco.intentConfidence;
    filtered.recentInteractions = uco.recentInteractions;

    auto fieldSetIt = taskFieldMap_.find(uco.parsedAction);
    const auto& relevantFields = (fieldSetIt != taskFieldMap_.end())
        ? fieldSetIt->second
        : taskFieldMap_[ParsedAction::UNKNOWN];

    // place_id (robot) ↔ geo_cluster (legacy storage)
    if (fieldRelevant(relevantFields, "place_id", "geo_cluster")) {
        filtered.geoCluster = uco.geoCluster;
    }
    if (fieldRelevant(relevantFields, "light_level", nullptr)) {
        filtered.lightLevel = uco.lightLevel;
    }
    if (fieldRelevant(relevantFields, "time_of_day", nullptr)) {
        filtered.timeOfDay = uco.timeOfDay;
    }
    if (fieldRelevant(relevantFields, "day_of_week", nullptr)) {
        filtered.dayOfWeek = uco.dayOfWeek;
    }
    // human_count ↔ passengers
    if (fieldRelevant(relevantFields, "human_count", "passengers")) {
        filtered.passengerCount = static_cast<int32_t>(uco.passengers.size());
    }
    if (fieldRelevant(relevantFields, "battery_pct", nullptr)) {
        filtered.batterySocPercent = uco.batterySocPercent;
    }
    // nearby_objects are folded into poiNearby at parse time
    if (fieldRelevant(relevantFields, "nearby_objects", "poi_nearby")) {
        filtered.currentApp = uco.currentApp;  // keep channel occupied for app/mode hints
        if (!uco.poiNearby.empty()) {
            filtered.geoCluster = filtered.geoCluster.value_or(uco.geoCluster);
        }
    }
    if (relevantFields.count("emergency_stop") || relevantFields.count("stress_level")) {
        filtered.stressLevel = uco.stressLevel;
    }

    NM_LOG_DEBUG("Attention gate: action=%s, filtered %zu fields",
                 parsedActionToString(uco.parsedAction).c_str(),
                 relevantFields.size());

    return filtered;
}

std::vector<std::string> AttentionGate::getRelevantFields(ParsedAction action) const {
    auto it = taskFieldMap_.find(action);
    if (it == taskFieldMap_.end()) return {};
    return std::vector<std::string>(it->second.begin(), it->second.end());
}

} // namespace neuromem
