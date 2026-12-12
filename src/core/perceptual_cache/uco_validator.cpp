#include "core/perceptual_cache/uco_validator.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <sstream>

#ifndef NEUROMEM_JSON_STUB
#include <nlohmann/json.hpp>
#endif

#include "common/logger.h"

namespace neuromem {

namespace {

ParsedAction parsedActionFromName(const std::string& actionStr) {
    if (actionStr == "CLIMATE_ADJUST") return ParsedAction::CLIMATE_ADJUST;
    if (actionStr == "MEDIA_CONTROL") return ParsedAction::MEDIA_CONTROL;
    if (actionStr == "NAVIGATION") return ParsedAction::NAVIGATION;
    if (actionStr == "SEAT_ADJUST") return ParsedAction::SEAT_ADJUST;
    if (actionStr == "LIGHTING_ADJUST") return ParsedAction::LIGHTING_ADJUST;
    if (actionStr == "WINDOW_CONTROL") return ParsedAction::WINDOW_CONTROL;
    if (actionStr == "BLUETOOTH_EVENT") return ParsedAction::BLUETOOTH_EVENT;
    if (actionStr == "CHILD_CARE") return ParsedAction::CHILD_CARE;
    if (actionStr == "VOICE_COMMAND") return ParsedAction::VOICE_COMMAND;
    if (actionStr == "SYSTEM_ALERT") return ParsedAction::SYSTEM_ALERT;
    if (actionStr == "ITEM_PLACEMENT") return ParsedAction::ITEM_PLACEMENT;
    if (actionStr == "TRIP_PLANNING") return ParsedAction::TRIP_PLANNING;
    return ParsedAction::UNKNOWN;
}

} // namespace

UcoValidator::UcoValidator(const Config& config) : config_(config) {
    // Built-in robot action defaults (overridden by actions_profile_path).
    robotActionMap_ = {
        {"NAVIGATE_TO", ParsedAction::NAVIGATION},
        {"PICK_PLACE", ParsedAction::ITEM_PLACEMENT},
        {"HANDOVER", ParsedAction::VOICE_COMMAND},
        {"OBJECT_LOCATE", ParsedAction::VOICE_COMMAND},
        {"CLEANING", ParsedAction::VOICE_COMMAND},
        {"CHARGE", ParsedAction::SYSTEM_ALERT},
        {"SOCIAL", ParsedAction::VOICE_COMMAND},
        {"PREFERENCE_QUERY", ParsedAction::VOICE_COMMAND},
        {"EMERGENCY_STOP", ParsedAction::SYSTEM_ALERT},
    };
    if (!config.domain.actionsProfilePath.empty()) {
        loadRobotActionProfile(config.domain.actionsProfilePath);
    }
}

void UcoValidator::loadRobotActionProfile(const std::string& path) {
#ifndef NEUROMEM_JSON_STUB
    std::ifstream in(path);
    if (!in.is_open()) {
        NM_LOG_WARN("UcoValidator: cannot open actions profile %s", path.c_str());
        return;
    }
    try {
        nlohmann::json doc;
        in >> doc;
        if (!doc.contains("actions") || !doc["actions"].is_array()) {
            return;
        }
        for (const auto& item : doc["actions"]) {
            if (!item.is_object()) continue;
            if (!item.contains("id") || !item["id"].is_string()) continue;
            if (!item.contains("maps_to") || !item["maps_to"].is_string()) continue;
            const auto id = item["id"].get<std::string>();
            const auto mapped = parsedActionFromName(item["maps_to"].get<std::string>());
            if (mapped != ParsedAction::UNKNOWN) {
                robotActionMap_[id] = mapped;
            }
        }
        NM_LOG_INFO("UcoValidator loaded %zu robot actions from %s",
                    robotActionMap_.size(), path.c_str());
    } catch (const std::exception& ex) {
        NM_LOG_WARN("UcoValidator actions profile parse error: %s", ex.what());
    }
#else
    (void)path;
#endif
}

ValidationResult UcoValidator::parseAndValidate(const std::string& jsonStr,
                                                 UnifiedContextObject& outUco) {
    ValidationResult result;

    if (jsonStr.empty()) {
        result.errorCode = ErrorCode::INVALID_UCO;
        result.errors.push_back("Empty JSON input");
        return result;
    }

#ifndef NEUROMEM_JSON_STUB
    // Production: use nlohmann/json for robust parsing
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(jsonStr);
    } catch (const nlohmann::json::parse_error& parseError) {
        result.errorCode = ErrorCode::INVALID_UCO;
        result.errors.push_back(std::string("JSON parse error: ") + parseError.what());
        return result;
    }

    auto getString = [&doc](const std::string& key, const std::string& defaultValue = "") -> std::string {
        if (doc.contains(key) && doc[key].is_string()) {
            return doc[key].get<std::string>();
        }
        return defaultValue;
    };

    auto getFloat = [&doc](const std::string& key, float defaultValue = 0.0f) -> float {
        if (doc.contains(key) && doc[key].is_number()) {
            return doc[key].get<float>();
        }
        return defaultValue;
    };

    auto getInt = [&doc](const std::string& key, int32_t defaultValue = 0) -> int32_t {
        if (doc.contains(key) && doc[key].is_number_integer()) {
            return doc[key].get<int32_t>();
        }
        return defaultValue;
    };

    auto getBool = [&doc](const std::string& key, bool defaultValue = false) -> bool {
        if (doc.contains(key) && doc[key].is_boolean()) {
            return doc[key].get<bool>();
        }
        return defaultValue;
    };

    // Parse fields
    outUco.schemaVersion = getString("schema_version", "3.0");
    outUco.contextId = getString("context_id");
    // Robot: session_id is the public name; trip_chain_id remains storage alias.
    outUco.tripChainId = getString("trip_chain_id");
    if (outUco.tripChainId.empty()) {
        outUco.tripChainId = getString("session_id");
    }
    outUco.rawText = getString("raw_text");

    // Agent control: persist_memory / memory.persist (default true)
    outUco.persistMemory = true;
    if (doc.contains("persist_memory") && doc["persist_memory"].is_boolean()) {
        outUco.persistMemory = doc["persist_memory"].get<bool>();
    } else if (doc.contains("memory") && doc["memory"].is_object()) {
        const auto& mem = doc["memory"];
        if (mem.contains("persist") && mem["persist"].is_boolean()) {
            outUco.persistMemory = mem["persist"].get<bool>();
        }
    }
    
    // Parse user_id from user object (e.g., "user": {"user_id": "xxx"})
    if (doc.contains("user") && doc["user"].is_object()) {
        if (doc["user"].contains("user_id") && doc["user"]["user_id"].is_string()) {
            outUco.userId = doc["user"]["user_id"].get<std::string>();
        }
        // Robot: humans_present → passengers
        if (doc["user"].contains("humans_present") && doc["user"]["humans_present"].is_array()) {
            for (const auto& human : doc["user"]["humans_present"]) {
                if (human.is_string()) {
                    outUco.passengers.push_back(human.get<std::string>());
                }
            }
        }
    }
    // Fallback to root-level user_id for backward compatibility
    if (outUco.userId.empty()) {
        outUco.userId = getString("user_id");
    }

    // Robot RCO: spatial.place_id / nearby_objects
    if (doc.contains("spatial") && doc["spatial"].is_object()) {
        const auto& spatial = doc["spatial"];
        if (spatial.contains("place_id") && spatial["place_id"].is_string()) {
            outUco.geoCluster = spatial["place_id"].get<std::string>();
        }
        if (spatial.contains("nearby_objects") && spatial["nearby_objects"].is_array()) {
            for (const auto& obj : spatial["nearby_objects"]) {
                if (obj.is_string()) {
                    outUco.poiNearby.push_back(obj.get<std::string>());
                }
            }
        }
    }

    // Robot RCO: robot_state.battery_pct / emergency_stop
    if (doc.contains("robot_state") && doc["robot_state"].is_object()) {
        const auto& rs = doc["robot_state"];
        if (rs.contains("battery_pct") && rs["battery_pct"].is_number()) {
            outUco.batterySocPercent = rs["battery_pct"].get<float>();
        }
        if (rs.contains("emergency_stop") && rs["emergency_stop"].is_boolean() &&
            rs["emergency_stop"].get<bool>()) {
            outUco.stressLevel = 1.0f;
        }
        if (rs.contains("mode") && rs["mode"].is_string()) {
            outUco.currentApp = rs["mode"].get<std::string>();
        }
    }

    // Robot oem_extensions convenience when present on RCO root
    if (doc.contains("home_id") || doc.contains("robot_id")) {
        nlohmann::json oem = doc.contains("oem_extensions") && doc["oem_extensions"].is_object()
            ? doc["oem_extensions"]
            : nlohmann::json::object();
        if (doc.contains("home_id")) oem["home_id"] = doc["home_id"];
        if (doc.contains("robot_id")) oem["robot_id"] = doc["robot_id"];
        oem["domain"] = "robot";
        if (doc.contains("user") && doc["user"].is_object() &&
            doc["user"].contains("role") && doc["user"]["role"].is_string()) {
            oem["role"] = doc["user"]["role"];
        }
        outUco.oemExtensions = oem.dump();
    }

    // Environment — fields are nested under "environment" in schema v3.0
    if (doc.contains("environment") && doc["environment"].is_object()) {
        const auto& env = doc["environment"];
        auto envGetString = [&env](const std::string& key, const std::string& def = "") -> std::string {
            if (env.contains(key) && env[key].is_string()) return env[key].get<std::string>();
            return def;
        };
        outUco.timeOfDay = parseTimeBin(envGetString("time_of_day"));
        outUco.dayOfWeek = parseDayType(envGetString("day_of_week"));

        // location is nested: environment.location.geo_cluster (legacy) or place_id
        if (env.contains("location") && env["location"].is_object()) {
            const auto& loc = env["location"];
            if (outUco.geoCluster.empty() && loc.contains("place_id") && loc["place_id"].is_string()) {
                outUco.geoCluster = loc["place_id"].get<std::string>();
            }
            if (outUco.geoCluster.empty() && loc.contains("geo_cluster") && loc["geo_cluster"].is_string()) {
                outUco.geoCluster = loc["geo_cluster"].get<std::string>();
            }
            if (loc.contains("poi_nearby") && loc["poi_nearby"].is_array()) {
                for (const auto& poi : loc["poi_nearby"]) {
                    if (poi.is_string()) {
                        outUco.poiNearby.push_back(poi.get<std::string>());
                    }
                }
            }
        }

        if (env.contains("light_level") && env["light_level"].is_string()) {
            outUco.lightLevel = parseLightLevel(env["light_level"].get<std::string>());
        }

        // Legacy cabin block (optional; robot RCO should omit)
        if (env.contains("cabin") && env["cabin"].is_object()) {
            const auto& cabin = env["cabin"];
            if (cabin.contains("temperature_c") && cabin["temperature_c"].is_number()) {
                outUco.cabinTemperatureCelsius = cabin["temperature_c"].get<float>();
            }
            if (cabin.contains("humidity_pct") && cabin["humidity_pct"].is_number()) {
                outUco.cabinHumidityPercent = cabin["humidity_pct"].get<float>();
            }
            if (cabin.contains("light_level") && cabin["light_level"].is_string()) {
                outUco.lightLevel = parseLightLevel(cabin["light_level"].get<std::string>());
            }
        }
    } else {
        // Fallback: read from root level for backward compatibility
        outUco.timeOfDay = parseTimeBin(getString("time_of_day"));
        outUco.dayOfWeek = parseDayType(getString("day_of_week"));
        outUco.geoCluster = getString("geo_cluster");
        outUco.cabinTemperatureCelsius = getFloat("temperature_c", 22.0f);
        outUco.cabinHumidityPercent = getFloat("humidity_pct", 50.0f);
        outUco.lightLevel = parseLightLevel(getString("light_level"));
    }

    // Vehicle state — nested under "vehicle_state" in schema v3.0
    if (doc.contains("vehicle_state") && doc["vehicle_state"].is_object()) {
        const auto& vs = doc["vehicle_state"];
        if (vs.contains("speed_kmh") && vs["speed_kmh"].is_number())
            outUco.speedKmh = vs["speed_kmh"].get<float>();
        if (vs.contains("battery_soc_pct") && vs["battery_soc_pct"].is_number())
            outUco.batterySocPercent = vs["battery_soc_pct"].get<float>();
        if (vs.contains("current_app") && vs["current_app"].is_string())
            outUco.currentApp = vs["current_app"].get<std::string>();
        if (vs.contains("bluetooth_connected") && vs["bluetooth_connected"].is_boolean())
            outUco.bluetoothConnected = vs["bluetooth_connected"].get<bool>();
        if (vs.contains("trip_duration_min") && vs["trip_duration_min"].is_number_integer())
            outUco.tripDurationMin = vs["trip_duration_min"].get<int32_t>();
    } else {
        outUco.speedKmh = getFloat("speed_kmh");
        outUco.batterySocPercent = getFloat("battery_soc_pct", 100.0f);
        outUco.currentApp = getString("current_app");
        outUco.bluetoothConnected = getBool("bluetooth_connected");
        outUco.tripDurationMin = getInt("trip_duration_min");
    }

    // Affective state — nested under "affective_state" in schema v3.0
    if (doc.contains("affective_state") && doc["affective_state"].is_object()) {
        const auto& aff = doc["affective_state"];
        if (aff.contains("driver_mood") && aff["driver_mood"].is_string())
            outUco.driverMood = parseMood(aff["driver_mood"].get<std::string>());
        if (aff.contains("stress_level") && aff["stress_level"].is_number())
            outUco.stressLevel = aff["stress_level"].get<float>();
        if (aff.contains("fatigue_score") && aff["fatigue_score"].is_number())
            outUco.fatigueScore = aff["fatigue_score"].get<float>();
    } else {
        outUco.driverMood = parseMood(getString("driver_mood"));
        outUco.stressLevel = getFloat("stress_level");
        outUco.fatigueScore = getFloat("fatigue_score");
    }

    // Passengers array — nested under "user.passengers" in schema v3.0
    if (doc.contains("user") && doc["user"].is_object() &&
        doc["user"].contains("passengers") && doc["user"]["passengers"].is_array()) {
        for (const auto& passenger : doc["user"]["passengers"]) {
            if (passenger.is_string()) {
                outUco.passengers.push_back(passenger.get<std::string>());
            }
        }
    } else if (doc.contains("passengers") && doc["passengers"].is_array()) {
        for (const auto& passenger : doc["passengers"]) {
            if (passenger.is_string()) {
                outUco.passengers.push_back(passenger.get<std::string>());
            }
        }
    }

    // Passenger count — root level field
    if (doc.contains("passenger_count") && doc["passenger_count"].is_number_integer()) {
        int32_t passengerCount = doc["passenger_count"].get<int32_t>();
        // If passengers array is empty but passenger_count is set, populate accordingly
        if (outUco.passengers.empty() && passengerCount > 0) {
            for (int32_t i = 0; i < passengerCount; ++i) {
                outUco.passengers.push_back(outUco.userId);
            }
        }
    }

    // POI nearby — already handled above in environment.location.poi_nearby
    // Fallback: root-level poi_nearby for backward compatibility
    if (outUco.poiNearby.empty() && doc.contains("poi_nearby") && doc["poi_nearby"].is_array()) {
        for (const auto& poi : doc["poi_nearby"]) {
            if (poi.is_string()) {
                outUco.poiNearby.push_back(poi.get<std::string>());
            }
        }
    }

    // OEM extensions (preserve as raw JSON string; merge with robot root fields if any)
    if (doc.contains("oem_extensions")) {
        if (outUco.oemExtensions.empty()) {
            outUco.oemExtensions = doc["oem_extensions"].dump();
        } else if (doc["oem_extensions"].is_object()) {
            try {
                auto merged = nlohmann::json::parse(outUco.oemExtensions);
                merged.update(doc["oem_extensions"]);
                outUco.oemExtensions = merged.dump();
            } catch (...) {
                outUco.oemExtensions = doc["oem_extensions"].dump();
            }
        }
    }

    // Parse intent fields (schema v3.0 nests raw_text / parsed_action under "intent")
    if (doc.contains("intent") && doc["intent"].is_object()) {
        const auto& intent = doc["intent"];
        if (outUco.rawText.empty() && intent.contains("raw_text") &&
            intent["raw_text"].is_string()) {
            outUco.rawText = intent["raw_text"].get<std::string>();
        }
        if (intent.contains("parsed_action") && intent["parsed_action"].is_string()) {
            outUco.parsedAction = parseActionString(intent["parsed_action"].get<std::string>());
        }
        if (intent.contains("confidence") && intent["confidence"].is_number()) {
            outUco.intentConfidence = intent["confidence"].get<float>();
        }
    }

    // Visual detections: prefer scene_objects; accept cabin_objects / spatial.visual_objects
    auto ingestVisualArray = [&](const nlohmann::json& arr) {
        if (!arr.is_array()) return;
        for (const auto& obj : arr) {
            if (!obj.is_object()) continue;
            CabinObjectDetection det;
            if (obj.contains("object_type") && obj["object_type"].is_string()) {
                det.objectType = obj["object_type"].get<std::string>();
            }
            if (obj.contains("display_name") && obj["display_name"].is_string()) {
                det.displayName = obj["display_name"].get<std::string>();
            }
            if (obj.contains("name") && det.displayName.empty() && obj["name"].is_string()) {
                det.displayName = obj["name"].get<std::string>();
            }
            if (obj.contains("location_in_cabin") && obj["location_in_cabin"].is_string()) {
                det.locationInCabin = obj["location_in_cabin"].get<std::string>();
            }
            if (det.locationInCabin.empty() && obj.contains("location") &&
                obj["location"].is_string()) {
                det.locationInCabin = obj["location"].get<std::string>();
            }
            if (det.locationInCabin.empty() && !outUco.geoCluster.empty()) {
                det.locationInCabin = outUco.geoCluster;
            }
            if (obj.contains("confidence") && obj["confidence"].is_number()) {
                det.confidence = obj["confidence"].get<float>();
            }
            if (det.objectType.empty() && det.displayName.empty()) continue;
            if (det.objectType.empty()) det.objectType = det.displayName;
            if (det.displayName.empty()) det.displayName = det.objectType;
            outUco.visualPerception.cabinObjects.push_back(std::move(det));
        }
    };

    if (doc.contains("visual_perception") && doc["visual_perception"].is_object()) {
        const auto& vp = doc["visual_perception"];
        if (vp.contains("scene_objects")) {
            ingestVisualArray(vp["scene_objects"]);
        } else if (vp.contains("cabin_objects")) {
            ingestVisualArray(vp["cabin_objects"]);
        }
    }
    if (outUco.visualPerception.cabinObjects.empty() &&
        doc.contains("spatial") && doc["spatial"].is_object() &&
        doc["spatial"].contains("visual_objects")) {
        ingestVisualArray(doc["spatial"]["visual_objects"]);
    }

#else
    // Fallback: simple string-based JSON parsing when nlohmann/json is unavailable
    auto extractString = [&jsonStr](const std::string& key) -> std::string {
        std::string searchKey = "\"" + key + "\":\"";
        auto pos = jsonStr.find(searchKey);
        if (pos == std::string::npos) {
            searchKey = "\"" + key + "\": \"";
            pos = jsonStr.find(searchKey);
        }
        if (pos == std::string::npos) return "";
        pos += searchKey.size();
        auto end = jsonStr.find("\"", pos);
        return (end != std::string::npos) ? jsonStr.substr(pos, end - pos) : "";
    };

    auto extractFloat = [&jsonStr](const std::string& key) -> float {
        std::string searchKey = "\"" + key + "\":";
        auto pos = jsonStr.find(searchKey);
        if (pos == std::string::npos) {
            searchKey = "\"" + key + "\": ";
            pos = jsonStr.find(searchKey);
        }
        if (pos == std::string::npos) return 0.0f;
        pos += searchKey.size();
        while (pos < jsonStr.size() && jsonStr[pos] == ' ') pos++;
        return std::atof(jsonStr.c_str() + pos);
    };

    auto extractInt = [&jsonStr](const std::string& key) -> int32_t {
        std::string searchKey = "\"" + key + "\":";
        auto pos = jsonStr.find(searchKey);
        if (pos == std::string::npos) {
            searchKey = "\"" + key + "\": ";
            pos = jsonStr.find(searchKey);
        }
        if (pos == std::string::npos) return 0;
        pos += searchKey.size();
        while (pos < jsonStr.size() && jsonStr[pos] == ' ') pos++;
        return std::atoi(jsonStr.c_str() + pos);
    };

    auto extractBool = [&jsonStr](const std::string& key) -> bool {
        std::string searchKey = "\"" + key + "\":";
        auto pos = jsonStr.find(searchKey);
        if (pos == std::string::npos) {
            searchKey = "\"" + key + "\": ";
            pos = jsonStr.find(searchKey);
        }
        if (pos == std::string::npos) return false;
        pos += searchKey.size();
        while (pos < jsonStr.size() && jsonStr[pos] == ' ') pos++;
        return (jsonStr.substr(pos, 4) == "true");
    };

    // Parse fields
    outUco.schemaVersion = extractString("schema_version");
    if (outUco.schemaVersion.empty()) outUco.schemaVersion = "3.0";

    outUco.contextId = extractString("context_id");
    outUco.tripChainId = extractString("trip_chain_id");
    outUco.userId = extractString("user_id");

    // Intent
    outUco.rawText = extractString("raw_text");
    outUco.parsedAction = parseActionString(extractString("parsed_action"));
    outUco.intentConfidence = extractFloat("confidence");

    // Agent control (legacy string parser): default persist
    outUco.persistMemory = true;
    if (jsonStr.find("\"persist_memory\":false") != std::string::npos ||
        jsonStr.find("\"persist_memory\": false") != std::string::npos ||
        jsonStr.find("\"persist\":false") != std::string::npos ||
        jsonStr.find("\"persist\": false") != std::string::npos) {
        outUco.persistMemory = false;
    }

    // Environment
    outUco.timeOfDay = parseTimeBin(extractString("time_of_day"));
    outUco.dayOfWeek = parseDayType(extractString("day_of_week"));
    outUco.geoCluster = extractString("geo_cluster");
    outUco.cabinTemperatureCelsius = extractFloat("temperature_c");
    outUco.cabinHumidityPercent = extractFloat("humidity_pct");
    outUco.lightLevel = parseLightLevel(extractString("light_level"));

    // Vehicle state
    outUco.speedKmh = extractFloat("speed_kmh");
    outUco.batterySocPercent = extractFloat("battery_soc_pct");
    outUco.currentApp = extractString("current_app");
    outUco.bluetoothConnected = extractBool("bluetooth_connected");
    outUco.tripDurationMin = extractInt("trip_duration_min");

    // Affective state
    outUco.driverMood = parseMood(extractString("driver_mood"));
    outUco.stressLevel = extractFloat("stress_level");
    outUco.fatigueScore = extractFloat("fatigue_score");
#endif

    // Set timestamp: prefer the value from the incoming JSON (ISO 8601)
    // so that EMUs preserve the logical event time.  Fall back to
    // system_clock::now() only when the field is missing or unparseable.
    outUco.timestamp = std::chrono::system_clock::now();  // default fallback

    // Extract the raw timestamp string directly from the raw JSON string.
    // This avoids depending on branch-local lambdas (getString / extractString)
    // that are only visible inside their respective #ifdef branches.
    {
        std::string tsStr;
        const std::string searchKey1 = "\"timestamp\":\"";
        const std::string searchKey2 = "\"timestamp\": \"";
        auto pos = jsonStr.find(searchKey1);
        size_t valStart = 0;
        if (pos != std::string::npos) {
            valStart = pos + searchKey1.size();
        } else {
            pos = jsonStr.find(searchKey2);
            if (pos != std::string::npos) {
                valStart = pos + searchKey2.size();
            }
        }
        if (pos != std::string::npos) {
            auto endPos = jsonStr.find("\"", valStart);
            if (endPos != std::string::npos) {
                tsStr = jsonStr.substr(valStart, endPos - valStart);
            }
        }

        if (!tsStr.empty()) {
            std::tm tm{};
            if (sscanf(tsStr.c_str(), "%d-%d-%dT%d:%d:%d",
                       &tm.tm_year, &tm.tm_mon, &tm.tm_mday,
                       &tm.tm_hour, &tm.tm_min, &tm.tm_sec) >= 6) {
                tm.tm_year -= 1900;
                tm.tm_mon -= 1;
                outUco.timestamp = std::chrono::system_clock::from_time_t(timegm(&tm));
            }
        }
    }

    // Align visual detection times with UCO event timestamp
    for (auto& obj : outUco.visualPerception.cabinObjects) {
        obj.detectedAt = outUco.timestamp;
    }

    // Validate
    result = validate(outUco);
    return result;
}

ValidationResult UcoValidator::validate(const UnifiedContextObject& uco) {
    ValidationResult result;

    auto schemaResult = validateSchemaVersion(uco);
    if (!schemaResult.isValid()) return schemaResult;

    auto requiredResult = validateRequiredFields(uco);
    result.warnings.insert(result.warnings.end(),
                           requiredResult.warnings.begin(), requiredResult.warnings.end());
    if (!requiredResult.isValid()) {
        result.errorCode = requiredResult.errorCode;
        result.errors = requiredResult.errors;
        return result;
    }

    auto rangeResult = validateFieldRanges(uco);
    result.warnings.insert(result.warnings.end(),
                           rangeResult.warnings.begin(), rangeResult.warnings.end());

    return result;
}

ValidationResult UcoValidator::validateSchemaVersion(const UnifiedContextObject& uco) {
    ValidationResult result;
    if (uco.schemaVersion != "robot-0.1" &&
        uco.schemaVersion != "3.0" && uco.schemaVersion != "2.0" &&
        uco.schemaVersion != "1.0") {
        result.errorCode = ErrorCode::SCHEMA_VALIDATION_FAILED;
        result.errors.push_back("Unsupported schema version: " + uco.schemaVersion);
    }
    return result;
}

ValidationResult UcoValidator::validateRequiredFields(const UnifiedContextObject& uco) {
    ValidationResult result;

    // context_id is required for traceability and deduplication
    if (uco.contextId.empty()) {
        result.errorCode = ErrorCode::INVALID_UCO;
        result.errors.push_back("context_id is required but empty");
        return result;
    }

    // raw_text is required — a UCO without any text content is meaningless
    if (uco.rawText.empty()) {
        result.errorCode = ErrorCode::INVALID_UCO;
        result.errors.push_back("raw_text is required but empty");
        return result;
    }

    // user_id and trip_chain_id are recommended but not strictly required
    if (uco.userId.empty()) {
        result.warnings.push_back("user_id is empty, using default user");
    }
    if (uco.tripChainId.empty()) {
        result.warnings.push_back("session_id/trip_chain_id is empty");
    }

    return result;
}

ValidationResult UcoValidator::validateFieldRanges(const UnifiedContextObject& uco) {
    ValidationResult result;

    if (uco.cabinTemperatureCelsius < -40.0f || uco.cabinTemperatureCelsius > 80.0f) {
        result.warnings.push_back("cabin temperature out of range: " +
                                  std::to_string(uco.cabinTemperatureCelsius));
    }

    if (uco.cabinHumidityPercent < 0.0f || uco.cabinHumidityPercent > 100.0f) {
        result.warnings.push_back("cabin humidity out of range: " +
                                  std::to_string(uco.cabinHumidityPercent));
    }

    if (uco.speedKmh < 0.0f || uco.speedKmh > 300.0f) {
        result.warnings.push_back("speed out of range: " + std::to_string(uco.speedKmh));
    }

    if (uco.stressLevel < 0.0f || uco.stressLevel > 1.0f) {
        result.warnings.push_back("stress level out of range: " + std::to_string(uco.stressLevel));
    }

    if (uco.fatigueScore < 0.0f || uco.fatigueScore > 1.0f) {
        result.warnings.push_back("fatigue score out of range: " + std::to_string(uco.fatigueScore));
    }

    if (uco.intentConfidence < 0.0f || uco.intentConfidence > 1.0f) {
        result.warnings.push_back("intent confidence out of range: " +
                                  std::to_string(uco.intentConfidence));
    }

    return result;
}

ParsedAction UcoValidator::parseActionString(const std::string& actionStr) {
    auto it = robotActionMap_.find(actionStr);
    if (it != robotActionMap_.end()) {
        return it->second;
    }
    return parsedActionFromName(actionStr);
}

TimeBin UcoValidator::parseTimeBin(const std::string& timeBinStr) {
    if (timeBinStr == "early_morning") return TimeBin::EARLY_MORNING;
    if (timeBinStr == "morning") return TimeBin::MORNING;
    if (timeBinStr == "afternoon") return TimeBin::AFTERNOON;
    if (timeBinStr == "evening") return TimeBin::EVENING;
    return TimeBin::MORNING;
}

DayType UcoValidator::parseDayType(const std::string& dayTypeStr) {
    if (dayTypeStr == "weekday") return DayType::WEEKDAY;
    if (dayTypeStr == "weekend") return DayType::WEEKEND;
    if (dayTypeStr == "holiday") return DayType::HOLIDAY;
    return DayType::WEEKDAY;
}

DriverMood UcoValidator::parseMood(const std::string& moodStr) {
    if (moodStr == "neutral") return DriverMood::NEUTRAL;
    if (moodStr == "happy") return DriverMood::HAPPY;
    if (moodStr == "frustrated") return DriverMood::FRUSTRATED;
    if (moodStr == "angry") return DriverMood::ANGRY;
    if (moodStr == "anxious") return DriverMood::ANXIOUS;
    if (moodStr == "tired") return DriverMood::TIRED;
    return DriverMood::UNKNOWN;
}

LightLevel UcoValidator::parseLightLevel(const std::string& levelStr) {
    if (levelStr == "dark") return LightLevel::DARK;
    if (levelStr == "dim") return LightLevel::DIM;
    if (levelStr == "bright") return LightLevel::BRIGHT;
    return LightLevel::UNKNOWN;
}

} // namespace neuromem
