#include "core/perceptual_cache/attention_gate.h"

#include "common/logger.h"

namespace neuromem {

AttentionGate::AttentionGate(const Config& config) : config_(config) {
    initializeFieldMaps();
}

void AttentionGate::initializeFieldMaps() {
    taskFieldMap_[ParsedAction::CLIMATE_ADJUST] = {
        "cabin_temperature", "cabin_humidity", "time_of_day",
        "geo_cluster", "passengers", "driver_mood", "stress_level"
    };

    taskFieldMap_[ParsedAction::MEDIA_CONTROL] = {
        "time_of_day", "passengers", "driver_mood", "stress_level",
        "geo_cluster", "current_app"
    };

    taskFieldMap_[ParsedAction::NAVIGATION] = {
        "geo_cluster", "poi_nearby", "trip_duration", "speed",
        "time_of_day", "day_of_week"
    };

    taskFieldMap_[ParsedAction::SEAT_ADJUST] = {
        "passengers", "trip_duration", "time_of_day"
    };

    taskFieldMap_[ParsedAction::LIGHTING_ADJUST] = {
        "light_level", "time_of_day", "speed"
    };

    taskFieldMap_[ParsedAction::WINDOW_CONTROL] = {
        "cabin_temperature", "cabin_humidity", "speed", "time_of_day"
    };

    taskFieldMap_[ParsedAction::BLUETOOTH_EVENT] = {
        "bluetooth", "current_app", "driver_mood"
    };

    taskFieldMap_[ParsedAction::CHILD_CARE] = {
        "passengers", "speed", "driver_mood", "stress_level",
        "cabin_temperature", "time_of_day"
    };

    taskFieldMap_[ParsedAction::VOICE_COMMAND] = {
        "time_of_day", "geo_cluster", "passengers", "driver_mood",
        "current_app", "trip_duration"
    };

    taskFieldMap_[ParsedAction::SYSTEM_ALERT] = {
        "speed", "bluetooth", "cabin_temperature", "driver_mood",
        "stress_level", "current_app"
    };

    taskFieldMap_[ParsedAction::ITEM_PLACEMENT] = {
        "geo_cluster", "passengers", "time_of_day"
    };

    taskFieldMap_[ParsedAction::TRIP_PLANNING] = {
        "geo_cluster", "poi_nearby", "time_of_day", "day_of_week",
        "passengers", "trip_duration"
    };

    // Default: include all fields for unknown actions
    taskFieldMap_[ParsedAction::UNKNOWN] = {
        "cabin_temperature", "cabin_humidity", "light_level",
        "geo_cluster", "time_of_day", "day_of_week",
        "driver_mood", "stress_level", "speed", "passengers",
        "current_app", "bluetooth", "trip_duration", "poi_nearby"
    };
}

FilteredUco AttentionGate::filter(const UnifiedContextObject& uco) {
    FilteredUco filtered;

    // Always include core fields
    filtered.contextId = uco.contextId;
    filtered.timestamp = uco.timestamp;
    filtered.tripChainId = uco.tripChainId;
    filtered.userId = uco.userId;
    filtered.parsedAction = uco.parsedAction;
    filtered.rawText = uco.rawText;
    filtered.intentConfidence = uco.intentConfidence;
    filtered.recentInteractions = uco.recentInteractions;

    // Get relevant fields for this task
    auto fieldSetIt = taskFieldMap_.find(uco.parsedAction);
    const auto& relevantFields = (fieldSetIt != taskFieldMap_.end())
        ? fieldSetIt->second
        : taskFieldMap_[ParsedAction::UNKNOWN];

    // Selectively populate optional fields
    if (relevantFields.count("cabin_temperature")) {
        filtered.cabinTemperatureCelsius = uco.cabinTemperatureCelsius;
    }
    if (relevantFields.count("cabin_humidity")) {
        filtered.cabinHumidityPercent = uco.cabinHumidityPercent;
    }
    if (relevantFields.count("light_level")) {
        filtered.lightLevel = uco.lightLevel;
    }
    if (relevantFields.count("geo_cluster")) {
        filtered.geoCluster = uco.geoCluster;
    }
    if (relevantFields.count("time_of_day")) {
        filtered.timeOfDay = uco.timeOfDay;
    }
    if (relevantFields.count("day_of_week")) {
        filtered.dayOfWeek = uco.dayOfWeek;
    }
    if (relevantFields.count("driver_mood")) {
        filtered.driverMood = uco.driverMood;
    }
    if (relevantFields.count("stress_level")) {
        filtered.stressLevel = uco.stressLevel;
    }
    if (relevantFields.count("speed")) {
        filtered.speedKmh = uco.speedKmh;
    }
    if (relevantFields.count("passengers")) {
        filtered.passengerCount = static_cast<int32_t>(uco.passengers.size());
    }
    if (relevantFields.count("current_app")) {
        filtered.currentApp = uco.currentApp;
    }
    if (relevantFields.count("bluetooth")) {
        filtered.bluetoothConnected = uco.bluetoothConnected;
    }
    if (relevantFields.count("trip_duration")) {
        filtered.tripDurationMin = uco.tripDurationMin;
    }

    NM_LOG_DEBUG("Attention gate: action=%s, filtered %zu/%zu fields",
                 parsedActionToString(uco.parsedAction).c_str(),
                 relevantFields.size(), 14UL);

    return filtered;
}

std::vector<std::string> AttentionGate::getRelevantFields(ParsedAction action) const {
    auto it = taskFieldMap_.find(action);
    if (it == taskFieldMap_.end()) return {};
    return std::vector<std::string>(it->second.begin(), it->second.end());
}

} // namespace neuromem
