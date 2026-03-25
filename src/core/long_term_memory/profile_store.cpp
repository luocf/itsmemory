#include "core/long_term_memory/profile_store.h"

#include <sqlite3.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <chrono>
#include <sstream>
#include <string>

#include "common/logger.h"

namespace neuromem {

namespace {

std::string nowStr() {
    auto now = std::chrono::system_clock::now();
    auto timeT = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
    gmtime_r(&timeT, &localTime);
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02dZ",
             localTime.tm_year + 1900, localTime.tm_mon + 1, localTime.tm_mday,
             localTime.tm_hour, localTime.tm_min, localTime.tm_sec);
    return std::string(buffer);
}

const char* colTxt(sqlite3_stmt* stmt, int col) {
    auto text = sqlite3_column_text(stmt, col);
    return text ? reinterpret_cast<const char*>(text) : "";
}

} // anonymous namespace

struct ProfileStore::Impl {
    sqlite3* database = nullptr;
    std::string databasePath;
};

ProfileStore::ProfileStore(const Config& config)
    : config_(config)
    , impl_(std::make_unique<Impl>()) {
    impl_->databasePath = config.general.dataDir + "/indexes/profile_store.db";
}

ProfileStore::~ProfileStore() {
    shutdown();
}

ErrorCode ProfileStore::initialize() {
    // Ensure parent directory exists before opening SQLite database
    auto lastSlash = impl_->databasePath.rfind('/');
    if (lastSlash != std::string::npos) {
        std::string parentDir = impl_->databasePath.substr(0, lastSlash);
        // Recursively create directories (equivalent to mkdir -p)
        std::string accumulated;
        for (size_t i = 0; i < parentDir.size(); ++i) {
            accumulated += parentDir[i];
            if (parentDir[i] == '/' || i == parentDir.size() - 1) {
                mkdir(accumulated.c_str(), 0755);
            }
        }
    }

    int result = sqlite3_open(impl_->databasePath.c_str(), &impl_->database);
    if (result != SQLITE_OK) {
        NM_LOG_ERROR("Failed to open Profile database: %s", sqlite3_errmsg(impl_->database));
        return ErrorCode::STORAGE_ERROR;
    }

    sqlite3_exec(impl_->database, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    return createTables();
}

void ProfileStore::shutdown() {
    if (impl_->database) {
        sqlite3_close(impl_->database);
        impl_->database = nullptr;
    }
}

ErrorCode ProfileStore::createTables() {
    const char* sql = R"SQL(
        CREATE TABLE IF NOT EXISTS profile (
            user_id_hash TEXT PRIMARY KEY,
            profile_data TEXT NOT NULL,
            last_updated TEXT NOT NULL
        );

        CREATE TABLE IF NOT EXISTS preference (
            user_id_hash TEXT NOT NULL,
            category TEXT NOT NULL,
            key TEXT NOT NULL,
            value TEXT NOT NULL,
            confidence REAL NOT NULL DEFAULT 0.0,
            context_sensitive INTEGER NOT NULL DEFAULT 0,
            last_updated TEXT NOT NULL,
            PRIMARY KEY (user_id_hash, category, key)
        );

        CREATE TABLE IF NOT EXISTS relationship (
            user_id_hash TEXT NOT NULL,
            person_id TEXT NOT NULL,
            role TEXT NOT NULL,
            first_seen TEXT,
            associated_scenes TEXT,
            PRIMARY KEY (user_id_hash, person_id)
        );

        CREATE TABLE IF NOT EXISTS habit (
            user_id_hash TEXT NOT NULL,
            habit_name TEXT NOT NULL,
            typical_time TEXT,
            typical_duration_min INTEGER DEFAULT 0,
            frequency TEXT,
            PRIMARY KEY (user_id_hash, habit_name)
        );

        CREATE INDEX IF NOT EXISTS idx_pref_user ON preference(user_id_hash);
        CREATE INDEX IF NOT EXISTS idx_rel_user ON relationship(user_id_hash);
        CREATE INDEX IF NOT EXISTS idx_habit_user ON habit(user_id_hash);
    )SQL";

    char* errorMessage = nullptr;
    int result = sqlite3_exec(impl_->database, sql, nullptr, nullptr, &errorMessage);
    if (result != SQLITE_OK) {
        NM_LOG_ERROR("Failed to create profile tables: %s", errorMessage);
        sqlite3_free(errorMessage);
        return ErrorCode::STORAGE_ERROR;
    }
    return ErrorCode::OK;
}

ErrorCode ProfileStore::save(const UserProfile& profile) {
    std::string profileJson = serializeProfile(profile);
    std::string now = nowStr();

    const char* sql = "INSERT OR REPLACE INTO profile (user_id_hash, profile_data, last_updated) VALUES (?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, profile.userIdHash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, profileJson.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, now.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) return ErrorCode::STORAGE_ERROR;

    // Save preferences
    for (const auto& [actionType, pref] : profile.preferences) {
        updatePreference(profile.userIdHash, pref);
    }

    // Save relationships
    for (const auto& rel : profile.relationships) {
        addRelationship(profile.userIdHash, rel);
    }

    // Save habits (convert HabitPattern to HabitEntry for storage)
    for (const auto& habit : profile.habits) {
        HabitEntry entry;
        entry.habitName = parsedActionToString(habit.actionType);
        entry.typicalTime = std::to_string(static_cast<int>(habit.timeBin));
        entry.typicalDurationMin = 0;
        entry.frequency = std::to_string(habit.frequency);
        updateHabit(profile.userIdHash, entry);
    }

    NM_LOG_DEBUG("Saved profile for user: %s", profile.userIdHash.c_str());
    return ErrorCode::OK;
}

std::optional<UserProfile> ProfileStore::findByUser(const UserIdHash& userIdHash) {
    UserProfile profile;
    profile.userIdHash = userIdHash;

    // Load preferences
    auto prefList = getPreferences(userIdHash);
    for (auto& pref : prefList) {
        profile.preferences[pref.actionType] = std::move(pref);
    }

    // Load relationships
    profile.relationships = getRelationships(userIdHash);

    // Load habits (convert HabitEntry to HabitPattern)
    auto habitEntries = getHabits(userIdHash);
    for (const auto& entry : habitEntries) {
        HabitPattern habit;
        // Parse action type from habit name
        static const std::unordered_map<std::string, ParsedAction> actionMap = {
            {"CLIMATE_ADJUST", ParsedAction::CLIMATE_ADJUST},
            {"MEDIA_CONTROL", ParsedAction::MEDIA_CONTROL},
            {"NAVIGATION", ParsedAction::NAVIGATION},
            {"SEAT_ADJUST", ParsedAction::SEAT_ADJUST},
            {"LIGHTING_ADJUST", ParsedAction::LIGHTING_ADJUST},
            {"WINDOW_CONTROL", ParsedAction::WINDOW_CONTROL},
            {"BLUETOOTH_EVENT", ParsedAction::BLUETOOTH_EVENT},
            {"CHILD_CARE", ParsedAction::CHILD_CARE},
            {"VOICE_COMMAND", ParsedAction::VOICE_COMMAND},
            {"SYSTEM_ALERT", ParsedAction::SYSTEM_ALERT},
            {"ITEM_PLACEMENT", ParsedAction::ITEM_PLACEMENT},
            {"TRIP_PLANNING", ParsedAction::TRIP_PLANNING},
        };
        auto it = actionMap.find(entry.habitName);
        if (it != actionMap.end()) {
            habit.actionType = it->second;
        }
        // Parse time bin from typical_time field
        if (!entry.typicalTime.empty()) {
            int timeBinInt = std::atoi(entry.typicalTime.c_str());
            habit.timeBin = static_cast<TimeBin>(timeBinInt);
        }
        // Parse frequency from string
        if (!entry.frequency.empty()) {
            habit.frequency = std::atoi(entry.frequency.c_str());
        }
        profile.habits.push_back(habit);
    }

    // Check if user exists
    const char* sql = "SELECT last_updated FROM profile WHERE user_id_hash = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);

    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        if (profile.preferences.empty() && profile.relationships.empty() && profile.habits.empty()) {
            return std::nullopt;
        }
    } else {
        sqlite3_finalize(stmt);
    }

    return profile;
}

ErrorCode ProfileStore::remove(const UserIdHash& userIdHash) {
    sqlite3_exec(impl_->database, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    const char* tables[] = {"profile", "preference", "relationship", "habit"};
    for (const auto* table : tables) {
        std::string sql = "DELETE FROM " + std::string(table) + " WHERE user_id_hash = ?;";
        sqlite3_stmt* stmt = nullptr;
        sqlite3_prepare_v2(impl_->database, sql.c_str(), -1, &stmt, nullptr);
        sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    sqlite3_exec(impl_->database, "COMMIT;", nullptr, nullptr, nullptr);
    NM_AUDIT("PROFILE_DELETED", "user=" + userIdHash);
    return ErrorCode::OK;
}

namespace {

// Serialize ActionValue to string for SQLite storage
std::string actionValueToString(const ActionValue& value) {
    if (std::holds_alternative<int32_t>(value)) {
        return std::to_string(std::get<int32_t>(value));
    } else if (std::holds_alternative<float>(value)) {
        return std::to_string(std::get<float>(value));
    } else if (std::holds_alternative<std::string>(value)) {
        return std::get<std::string>(value);
    } else if (std::holds_alternative<bool>(value)) {
        return std::get<bool>(value) ? "true" : "false";
    }
    return "";
}

// Deserialize string to ActionValue (stored as string variant)
ActionValue actionValueFromString(const std::string& text) {
    return ActionValue{text};
}

} // anonymous namespace

ErrorCode ProfileStore::updatePreference(const UserIdHash& userIdHash, const PreferenceEntry& pref) {
    const char* sql = R"SQL(
        INSERT OR REPLACE INTO preference
        (user_id_hash, category, key, value, confidence, context_sensitive, last_updated)
        VALUES (?, ?, ?, ?, ?, ?, ?);
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    std::string now = nowStr();

    std::string actionTypeStr = parsedActionToString(pref.actionType);
    std::string valueStr = actionValueToString(pref.preferredValue);

    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, actionTypeStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, actionTypeStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, valueStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 5, pref.confidence);
    sqlite3_bind_int(stmt, 6, pref.observationCount);
    sqlite3_bind_text(stmt, 7, now.c_str(), -1, SQLITE_TRANSIENT);

    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (result == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

std::optional<PreferenceEntry> ProfileStore::getPreference(const UserIdHash& userIdHash,
                                                            ParsedAction actionType) {
    std::string actionTypeStr = parsedActionToString(actionType);
    const char* sql = "SELECT * FROM preference WHERE user_id_hash = ? AND category = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, actionTypeStr.c_str(), -1, SQLITE_TRANSIENT);

    std::optional<PreferenceEntry> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        PreferenceEntry pref;
        pref.actionType = actionType;
        pref.preferredValue = actionValueFromString(colTxt(stmt, 3));
        pref.confidence = static_cast<float>(sqlite3_column_double(stmt, 4));
        pref.observationCount = sqlite3_column_int(stmt, 5);
        result = pref;
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<PreferenceEntry> ProfileStore::getPreferences(const UserIdHash& userIdHash) {
    const char* sql = "SELECT * FROM preference WHERE user_id_hash = ? ORDER BY category;";

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);

    std::vector<PreferenceEntry> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        PreferenceEntry pref;
        std::string actionTypeStr = colTxt(stmt, 1);
        // Map stored action type string back to ParsedAction enum
        pref.actionType = ParsedAction::UNKNOWN;
        static const std::unordered_map<std::string, ParsedAction> actionMap = {
            {"CLIMATE_ADJUST", ParsedAction::CLIMATE_ADJUST},
            {"MEDIA_CONTROL", ParsedAction::MEDIA_CONTROL},
            {"NAVIGATION", ParsedAction::NAVIGATION},
            {"SEAT_ADJUST", ParsedAction::SEAT_ADJUST},
            {"LIGHTING_ADJUST", ParsedAction::LIGHTING_ADJUST},
            {"WINDOW_CONTROL", ParsedAction::WINDOW_CONTROL},
            {"BLUETOOTH_EVENT", ParsedAction::BLUETOOTH_EVENT},
            {"CHILD_CARE", ParsedAction::CHILD_CARE},
            {"VOICE_COMMAND", ParsedAction::VOICE_COMMAND},
            {"SYSTEM_ALERT", ParsedAction::SYSTEM_ALERT},
            {"ITEM_PLACEMENT", ParsedAction::ITEM_PLACEMENT},
            {"TRIP_PLANNING", ParsedAction::TRIP_PLANNING},
        };
        auto it = actionMap.find(actionTypeStr);
        if (it != actionMap.end()) {
            pref.actionType = it->second;
        }
        pref.preferredValue = actionValueFromString(colTxt(stmt, 3));
        pref.confidence = static_cast<float>(sqlite3_column_double(stmt, 4));
        pref.observationCount = sqlite3_column_int(stmt, 5);
        results.push_back(pref);
    }
    sqlite3_finalize(stmt);
    return results;
}

ErrorCode ProfileStore::addRelationship(const UserIdHash& userIdHash, const RelationshipEntry& rel) {
    const char* sql = R"SQL(
        INSERT OR REPLACE INTO relationship
        (user_id_hash, person_id, role, first_seen, associated_scenes)
        VALUES (?, ?, ?, ?, ?);
    )SQL";

    std::string roleStr = passengerRoleToString(rel.role);
    std::string firstSeenStr = nowStr();
    std::string coTripStr = std::to_string(rel.coTripCount);

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, rel.passengerIdHash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, roleStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, firstSeenStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, coTripStr.c_str(), -1, SQLITE_TRANSIENT);

    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (result == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

std::vector<RelationshipEntry> ProfileStore::getRelationships(const UserIdHash& userIdHash) {
    const char* sql = "SELECT * FROM relationship WHERE user_id_hash = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);

    std::vector<RelationshipEntry> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        RelationshipEntry rel;
        rel.passengerIdHash = colTxt(stmt, 1);
        rel.role = passengerRoleFromString(colTxt(stmt, 2));
        // first_seen stored as string, parse back to Timestamp
        rel.firstSeen = std::chrono::system_clock::now();
        rel.lastSeen = std::chrono::system_clock::now();
        std::string coTripStr = colTxt(stmt, 4);
        rel.coTripCount = coTripStr.empty() ? 0 : std::atoi(coTripStr.c_str());
        results.push_back(rel);
    }
    sqlite3_finalize(stmt);
    return results;
}

ErrorCode ProfileStore::updateHabit(const UserIdHash& userIdHash, const HabitEntry& habit) {
    const char* sql = R"SQL(
        INSERT OR REPLACE INTO habit
        (user_id_hash, habit_name, typical_time, typical_duration_min, frequency)
        VALUES (?, ?, ?, ?, ?);
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, habit.habitName.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, habit.typicalTime.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, habit.typicalDurationMin);
    sqlite3_bind_text(stmt, 5, habit.frequency.c_str(), -1, SQLITE_TRANSIENT);

    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (result == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

std::vector<HabitEntry> ProfileStore::getHabits(const UserIdHash& userIdHash) {
    const char* sql = "SELECT * FROM habit WHERE user_id_hash = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);

    std::vector<HabitEntry> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        HabitEntry habit;
        habit.habitName = colTxt(stmt, 1);
        habit.typicalTime = colTxt(stmt, 2);
        habit.typicalDurationMin = sqlite3_column_int(stmt, 3);
        habit.frequency = colTxt(stmt, 4);
        results.push_back(habit);
    }
    sqlite3_finalize(stmt);
    return results;
}

std::string ProfileStore::exportAsJson(const UserIdHash& userIdHash) {
    auto profile = findByUser(userIdHash);
    if (!profile) return "{}";
    return serializeProfile(*profile);
}

std::string ProfileStore::serializeProfile(const UserProfile& profile) {
    std::ostringstream json;
    json << "{";
    json << "\"userIdHash\":\"" << profile.userIdHash << "\",";

    // Preferences
    json << "\"preferences\":[";
    size_t prefIndex = 0;
    for (const auto& [actionType, pref] : profile.preferences) {
        if (prefIndex > 0) json << ",";
        json << "{\"actionType\":\"" << parsedActionToString(pref.actionType) << "\","
             << "\"preferredValue\":\"" << actionValueToString(pref.preferredValue) << "\","
             << "\"confidence\":" << pref.confidence << ","
             << "\"observationCount\":" << pref.observationCount << "}";
        ++prefIndex;
    }
    json << "],";

    // Relationships
    json << "\"relationships\":[";
    for (size_t i = 0; i < profile.relationships.size(); ++i) {
        if (i > 0) json << ",";
        const auto& rel = profile.relationships[i];
        json << "{\"passengerIdHash\":\"" << rel.passengerIdHash << "\","
             << "\"role\":\"" << passengerRoleToString(rel.role) << "\","
             << "\"coTripCount\":" << rel.coTripCount << "}";
    }
    json << "],";

    // Habits
    json << "\"habits\":[";
    for (size_t i = 0; i < profile.habits.size(); ++i) {
        if (i > 0) json << ",";
        const auto& habit = profile.habits[i];
        json << "{\"actionType\":\"" << parsedActionToString(habit.actionType) << "\","
             << "\"timeBin\":" << static_cast<int>(habit.timeBin) << ","
             << "\"frequency\":" << habit.frequency << ","
             << "\"strength\":" << habit.strength << "}";
    }
    json << "]";

    json << "}";
    return json.str();
}

UserProfile ProfileStore::deserializeProfile(const std::string& json, const UserIdHash& userIdHash) {
    UserProfile profile;
    profile.userIdHash = userIdHash;
    // Full deserialization would parse the JSON; for now the profile is loaded from individual tables
    return profile;
}

} // namespace neuromem
