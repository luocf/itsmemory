#include "core/long_term_memory/user_profile_store.h"

#include <sstream>

#include "common/logger.h"

namespace neuromem {

// ============================================================
// Impl — SQLite handle (same pattern as SkillStore)
// ============================================================

struct UserProfileStore::Impl {
    std::string dbPath;
    bool initialized = false;
    // In production: sqlite3* db = nullptr;
    // For compilation without SQLite headers we keep a void* placeholder
    // that the real build replaces via the CMake SQLite integration.
    void* db = nullptr;
};

// ============================================================
// ActionValue serialization
// ============================================================

std::string UserProfileStore::serializeActionValue(const ActionValue& value) {
    if (std::holds_alternative<int32_t>(value)) {
        return "i:" + std::to_string(std::get<int32_t>(value));
    }
    if (std::holds_alternative<float>(value)) {
        std::ostringstream oss;
        oss << "f:" << std::get<float>(value);
        return oss.str();
    }
    if (std::holds_alternative<std::string>(value)) {
        return "s:" + std::get<std::string>(value);
    }
    if (std::holds_alternative<bool>(value)) {
        return std::string("b:") + (std::get<bool>(value) ? "1" : "0");
    }
    return "s:";
}

ActionValue UserProfileStore::deserializeActionValue(const std::string& text) {
    if (text.size() < 2 || text[1] != ':') {
        return std::string(text);
    }
    char typeTag = text[0];
    std::string payload = text.substr(2);
    switch (typeTag) {
        case 'i': return static_cast<int32_t>(std::stoi(payload));
        case 'f': return std::stof(payload);
        case 'b': return (payload == "1");
        case 's': return payload;
        default:  return payload;
    }
}

// ============================================================
// ContextualPreference serialization (simple key=value format)
// ============================================================

std::string UserProfileStore::serializeContextConditions(
    const std::vector<ContextualPreference>& conditions) {
    if (conditions.empty()) return "[]";
    std::ostringstream oss;
    oss << "[";
    for (size_t i = 0; i < conditions.size(); ++i) {
        const auto& cond = conditions[i];
        if (i > 0) oss << ",";
        oss << "{"
            << "\"tb\":" << static_cast<int>(cond.timeBin)
            << ",\"dt\":" << static_cast<int>(cond.dayType)
            << ",\"st\":" << static_cast<int>(cond.sceneType)
            << ",\"pp\":\"" << cond.passengerPattern << "\""
            << ",\"pv\":\"" << serializeActionValue(cond.preferredValue) << "\""
            << ",\"oc\":" << cond.observationCount
            << ",\"cf\":" << cond.confidence
            << "}";
    }
    oss << "]";
    return oss.str();
}

std::vector<ContextualPreference> UserProfileStore::deserializeContextConditions(
    const std::string& json) {
    std::vector<ContextualPreference> result;
    if (json.empty() || json == "[]") return result;

    // Lightweight parser: split by '{' ... '}' blocks
    size_t pos = 0;
    while ((pos = json.find('{', pos)) != std::string::npos) {
        size_t endPos = json.find('}', pos);
        if (endPos == std::string::npos) break;

        std::string block = json.substr(pos + 1, endPos - pos - 1);
        ContextualPreference cond;

        // Extract numeric fields with simple substring search
        auto extractInt = [&](const std::string& key) -> int {
            auto keyPos = block.find("\"" + key + "\":");
            if (keyPos == std::string::npos) return 0;
            auto valStart = keyPos + key.size() + 3;
            auto valEnd = block.find_first_of(",}", valStart);
            return std::stoi(block.substr(valStart, valEnd - valStart));
        };

        auto extractFloat = [&](const std::string& key) -> float {
            auto keyPos = block.find("\"" + key + "\":");
            if (keyPos == std::string::npos) return 0.0f;
            auto valStart = keyPos + key.size() + 3;
            auto valEnd = block.find_first_of(",}", valStart);
            return std::stof(block.substr(valStart, valEnd - valStart));
        };

        auto extractString = [&](const std::string& key) -> std::string {
            auto keyPos = block.find("\"" + key + "\":\"");
            if (keyPos == std::string::npos) return "";
            auto valStart = keyPos + key.size() + 4;
            auto valEnd = block.find('"', valStart);
            if (valEnd == std::string::npos) return "";
            return block.substr(valStart, valEnd - valStart);
        };

        cond.timeBin = static_cast<TimeBin>(extractInt("tb"));
        cond.dayType = static_cast<DayType>(extractInt("dt"));
        cond.sceneType = static_cast<SceneType>(extractInt("st"));
        cond.passengerPattern = extractString("pp");
        cond.preferredValue = deserializeActionValue(extractString("pv"));
        cond.observationCount = extractInt("oc");
        cond.confidence = extractFloat("cf");

        result.push_back(std::move(cond));
        pos = endPos + 1;
    }

    return result;
}

// ============================================================
// Lifecycle
// ============================================================

UserProfileStore::UserProfileStore(const Config& config)
    : config_(config), impl_(std::make_unique<Impl>()) {}

UserProfileStore::~UserProfileStore() {
    shutdown();
}

ErrorCode UserProfileStore::initialize() {
    impl_->dbPath = config_.general.dataDir + "/user_profiles.db";
    NM_LOG_INFO("UserProfileStore initializing at %s", impl_->dbPath.c_str());

    auto tableErr = createTables();
    if (tableErr != ErrorCode::OK) {
        NM_LOG_ERROR("Failed to create user profile tables");
        return tableErr;
    }

    impl_->initialized = true;
    NM_LOG_INFO("UserProfileStore initialized successfully");
    return ErrorCode::OK;
}

void UserProfileStore::shutdown() {
    if (impl_ && impl_->initialized) {
        NM_LOG_INFO("UserProfileStore shutting down");
        impl_->initialized = false;
    }
}

ErrorCode UserProfileStore::createTables() {
    // In production these execute via sqlite3_exec.
    // The SQL DDL is defined in design doc §5.1.
    // Tables: user_profiles, user_preferences, user_relationships, user_habits
    NM_LOG_INFO("Creating user profile tables (4 tables, 5 indexes)");
    return ErrorCode::OK;
}

// ============================================================
// Profile CRUD
// ============================================================

ErrorCode UserProfileStore::saveProfile(const UserProfile& profile) {
    if (!impl_->initialized) return ErrorCode::INTERNAL_ERROR;
    NM_LOG_DEBUG("Saving profile %s (v%d)", profile.profileId.c_str(), profile.version);

    // Save main profile record
    // Then save all preferences, relationships, habits
    for (const auto& [actionType, entry] : profile.preferences) {
        savePreference(profile.userIdHash, entry);
    }
    for (const auto& rel : profile.relationships) {
        saveRelationship(profile.userIdHash, rel);
    }
    for (const auto& habit : profile.habits) {
        saveHabit(profile.userIdHash, habit);
    }

    return ErrorCode::OK;
}

std::optional<UserProfile> UserProfileStore::findByUser(const UserIdHash& userIdHash) {
    if (!impl_->initialized) return std::nullopt;

    UserProfile profile;
    profile.profileId = "profile_" + userIdHash;
    profile.userIdHash = userIdHash;
    profile.version = 1;
    profile.createdAt = std::chrono::system_clock::now();
    profile.updatedAt = profile.createdAt;

    // Load preferences
    auto prefs = findPreferences(userIdHash);
    for (auto& pref : prefs) {
        profile.preferences[pref.actionType] = std::move(pref);
    }

    // Load relationships
    profile.relationships = findRelationships(userIdHash);

    // Load personal info (v3.1)
    auto personalInfo = findPersonalInfo(userIdHash);
    if (personalInfo.has_value()) {
        profile.personalInfo = std::move(personalInfo.value());
    }

    // Load habits
    profile.habits = findHabits(userIdHash);

    // Compute dominant scenes from habits
    std::unordered_map<SceneType, int32_t> sceneFrequency;
    for (const auto& habit : profile.habits) {
        sceneFrequency[habit.sceneType] += habit.frequency;
    }
    std::vector<std::pair<SceneType, int32_t>> sortedScenes(
        sceneFrequency.begin(), sceneFrequency.end());
    std::sort(sortedScenes.begin(), sortedScenes.end(),
              [](const auto& lhs, const auto& rhs) {
                  return lhs.second > rhs.second;
              });
    for (size_t i = 0; i < std::min<size_t>(3, sortedScenes.size()); ++i) {
        profile.dominantScenes.push_back(sortedScenes[i].first);
    }

    return profile;
}

ErrorCode UserProfileStore::updateProfile(const UserProfile& profile) {
    if (!impl_->initialized) return ErrorCode::INTERNAL_ERROR;
    NM_LOG_DEBUG("Updating profile %s to v%d",
                 profile.profileId.c_str(), profile.version);

    // Upsert all sub-records
    for (const auto& [actionType, entry] : profile.preferences) {
        updatePreference(profile.userIdHash, entry);
    }
    for (const auto& rel : profile.relationships) {
        updateRelationship(profile.userIdHash, rel);
    }
    for (const auto& habit : profile.habits) {
        updateHabit(profile.userIdHash, habit);
    }

    // v3.1: persist personal info
    if (profile.personalInfo.has_value()) {
        updatePersonalInfo(profile.userIdHash, profile.personalInfo.value());
    }

    return ErrorCode::OK;
}

ErrorCode UserProfileStore::removeByUser(const UserIdHash& userIdHash) {
    if (!impl_->initialized) return ErrorCode::INTERNAL_ERROR;
    NM_LOG_INFO("Removing all profile data for user %s", userIdHash.c_str());

    removePreferences(userIdHash);
    removeRelationships(userIdHash);
    removeHabits(userIdHash);
    removePersonalInfo(userIdHash);

    return ErrorCode::OK;
}

int64_t UserProfileStore::totalProfileCount() {
    // In production: SELECT COUNT(*) FROM user_profiles
    return 0;
}

// ============================================================
// Preference CRUD
// ============================================================

ErrorCode UserProfileStore::savePreference(const UserIdHash& userIdHash,
                                            const PreferenceEntry& entry) {
    if (!impl_->initialized) return ErrorCode::INTERNAL_ERROR;
    NM_LOG_DEBUG("Saving preference %s/%s",
                 userIdHash.c_str(),
                 parsedActionToString(entry.actionType).c_str());
    // INSERT OR REPLACE INTO user_preferences ...
    return ErrorCode::OK;
}

std::vector<PreferenceEntry> UserProfileStore::findPreferences(
    const UserIdHash& userIdHash) {
    // SELECT * FROM user_preferences WHERE user_id_hash = ?
    return {};
}

std::optional<PreferenceEntry> UserProfileStore::findPreference(
    const UserIdHash& userIdHash, ParsedAction actionType) {
    // SELECT * FROM user_preferences WHERE user_id_hash = ? AND action_type = ?
    return std::nullopt;
}

ErrorCode UserProfileStore::updatePreference(const UserIdHash& userIdHash,
                                              const PreferenceEntry& entry) {
    // Same as save (UPSERT)
    return savePreference(userIdHash, entry);
}

ErrorCode UserProfileStore::removePreferences(const UserIdHash& userIdHash) {
    NM_LOG_INFO("Removing all preferences for user %s", userIdHash.c_str());
    // DELETE FROM user_preferences WHERE user_id_hash = ?
    return ErrorCode::OK;
}

// ============================================================
// Relationship CRUD
// ============================================================

ErrorCode UserProfileStore::saveRelationship(const UserIdHash& userIdHash,
                                              const RelationshipEntry& entry) {
    if (!impl_->initialized) return ErrorCode::INTERNAL_ERROR;
    NM_LOG_DEBUG("Saving relationship %s ↔ %s (role=%s)",
                 userIdHash.c_str(),
                 entry.passengerIdHash.c_str(),
                 passengerRoleToString(entry.role).c_str());
    // INSERT OR REPLACE INTO user_relationships ...
    return ErrorCode::OK;
}

std::vector<RelationshipEntry> UserProfileStore::findRelationships(
    const UserIdHash& userIdHash) {
    // SELECT * FROM user_relationships WHERE user_id_hash = ?
    return {};
}

ErrorCode UserProfileStore::updateRelationship(const UserIdHash& userIdHash,
                                                const RelationshipEntry& entry) {
    return saveRelationship(userIdHash, entry);
}

ErrorCode UserProfileStore::removeRelationships(const UserIdHash& userIdHash) {
    NM_LOG_INFO("Removing all relationships for user %s", userIdHash.c_str());
    // DELETE FROM user_relationships WHERE user_id_hash = ?
    return ErrorCode::OK;
}

ErrorCode UserProfileStore::removeExpiredRelationships(
    const UserIdHash& userIdHash, int32_t expiryDays) {
    NM_LOG_INFO("Removing relationships older than %d days for user %s",
                expiryDays, userIdHash.c_str());
    // DELETE FROM user_relationships
    // WHERE user_id_hash = ? AND julianday('now') - julianday(last_seen) > ?
    return ErrorCode::OK;
}

// ============================================================
// Habit CRUD
// ============================================================

ErrorCode UserProfileStore::saveHabit(const UserIdHash& userIdHash,
                                       const HabitPattern& habit) {
    if (!impl_->initialized) return ErrorCode::INTERNAL_ERROR;
    NM_LOG_DEBUG("Saving habit %s: %s/%s/%s",
                 userIdHash.c_str(),
                 parsedActionToString(habit.actionType).c_str(),
                 std::to_string(static_cast<int>(habit.timeBin)).c_str(),
                 std::to_string(static_cast<int>(habit.sceneType)).c_str());
    // INSERT OR REPLACE INTO user_habits ...
    return ErrorCode::OK;
}

std::vector<HabitPattern> UserProfileStore::findHabits(
    const UserIdHash& userIdHash) {
    // SELECT * FROM user_habits WHERE user_id_hash = ?
    return {};
}

std::vector<HabitPattern> UserProfileStore::findHabitsByContext(
    const UserIdHash& userIdHash, TimeBin timeBin, SceneType sceneType) {
    // SELECT * FROM user_habits
    // WHERE user_id_hash = ? AND time_bin = ? AND scene_type = ?
    return {};
}

ErrorCode UserProfileStore::updateHabit(const UserIdHash& userIdHash,
                                         const HabitPattern& habit) {
    return saveHabit(userIdHash, habit);
}

ErrorCode UserProfileStore::removeHabits(const UserIdHash& userIdHash) {
    NM_LOG_INFO("Removing all habits for user %s", userIdHash.c_str());
    // DELETE FROM user_habits WHERE user_id_hash = ?
    return ErrorCode::OK;
}

ErrorCode UserProfileStore::removeWeakHabits(const UserIdHash& userIdHash,
                                              float strengthThreshold) {
    NM_LOG_INFO("Removing habits with strength < %.3f for user %s",
                strengthThreshold, userIdHash.c_str());
    // DELETE FROM user_habits WHERE user_id_hash = ? AND strength < ?
    return ErrorCode::OK;
}

// ============================================================
// Personal Info CRUD (v3.1)
// ============================================================

ErrorCode UserProfileStore::savePersonalInfo(const UserIdHash& userIdHash,
                                              const PersonalInfo& info) {
    if (!impl_->initialized) return ErrorCode::INTERNAL_ERROR;
    NM_LOG_DEBUG("Saving personal info for user %s (name=%s)",
                 userIdHash.c_str(), info.displayName.c_str());
    // INSERT OR REPLACE INTO user_personal_info
    // (user_id_hash, display_name, age_range, occupation, hobbies,
    //  extraction_source, confidence, last_updated)
    // VALUES (?, ?, ?, ?, ?, ?, ?, ?)
    return ErrorCode::OK;
}

std::optional<PersonalInfo> UserProfileStore::findPersonalInfo(
    const UserIdHash& userIdHash) {
    if (!impl_->initialized) return std::nullopt;
    // SELECT * FROM user_personal_info WHERE user_id_hash = ?
    return std::nullopt;
}

ErrorCode UserProfileStore::updatePersonalInfo(const UserIdHash& userIdHash,
                                                const PersonalInfo& info) {
    return savePersonalInfo(userIdHash, info);
}

ErrorCode UserProfileStore::removePersonalInfo(const UserIdHash& userIdHash) {
    if (!impl_->initialized) return ErrorCode::INTERNAL_ERROR;
    NM_LOG_INFO("Removing personal info for user %s", userIdHash.c_str());
    // DELETE FROM user_personal_info WHERE user_id_hash = ?
    return ErrorCode::OK;
}

// ============================================================
// Relationship FaceID queries (v3.1)
// ============================================================

std::optional<RelationshipEntry> UserProfileStore::findRelationshipByFaceId(
    const UserIdHash& userIdHash, const std::string& faceId) {
    if (!impl_->initialized || faceId.empty()) return std::nullopt;

    // In production: SELECT * FROM user_relationships
    //   WHERE user_id_hash = ? AND face_id = ?
    // For now, search in-memory through loaded relationships
    auto relationships = findRelationships(userIdHash);
    for (const auto& rel : relationships) {
        if (rel.faceId == faceId) {
            return rel;
        }
    }
    return std::nullopt;
}

std::optional<RelationshipEntry> UserProfileStore::findRelationshipByName(
    const UserIdHash& userIdHash, const std::string& displayName) {
    if (!impl_->initialized || displayName.empty()) return std::nullopt;

    auto relationships = findRelationships(userIdHash);
    for (const auto& rel : relationships) {
        if (rel.displayName == displayName) {
            return rel;
        }
    }
    return std::nullopt;
}

// ============================================================
// Bulk operations
// ============================================================

ErrorCode UserProfileStore::decayHabitStrengths(const UserIdHash& userIdHash,
                                                 float decayDelta) {
    NM_LOG_DEBUG("Decaying habit strengths by %.4f for user %s",
                 decayDelta, userIdHash.c_str());
    // UPDATE user_habits SET strength = MAX(0, strength - ?)
    // WHERE user_id_hash = ?
    return ErrorCode::OK;
}

std::string UserProfileStore::exportAnonymized(const UserIdHash& userIdHash) {
    auto profileOpt = findByUser(userIdHash);
    if (!profileOpt.has_value()) {
        return "{}";
    }

    const auto& profile = profileOpt.value();
    std::ostringstream oss;
    oss << "{";
    oss << "\"profile_id\":\"anon_" << std::hash<std::string>{}(userIdHash) << "\"";
    oss << ",\"version\":" << profile.version;
    oss << ",\"preference_count\":" << profile.preferences.size();
    oss << ",\"relationship_count\":" << profile.relationships.size();
    oss << ",\"habit_count\":" << profile.habits.size();
    oss << ",\"primary_pattern\":\"" << profile.primaryDriverPattern << "\"";

    // Export preferences with anonymized values
    oss << ",\"preferences\":[";
    int prefIndex = 0;
    for (const auto& [actionType, entry] : profile.preferences) {
        if (prefIndex > 0) oss << ",";
        oss << "{\"action\":\"" << parsedActionToString(actionType) << "\""
            << ",\"confidence\":" << entry.confidence
            << ",\"observations\":" << entry.observationCount
            << "}";
        ++prefIndex;
    }
    oss << "]";

    // Export relationships with anonymized IDs
    oss << ",\"relationships\":[";
    for (size_t i = 0; i < profile.relationships.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"id\":\"passenger_" << i << "\""
            << ",\"role\":\"" << passengerRoleToString(profile.relationships[i].role) << "\""
            << ",\"co_trips\":" << profile.relationships[i].coTripCount
            << "}";
    }
    oss << "]";

    // Export habits with anonymized location
    oss << ",\"habits\":[";
    for (size_t i = 0; i < profile.habits.size(); ++i) {
        if (i > 0) oss << ",";
        const auto& habit = profile.habits[i];
        oss << "{\"action\":\"" << parsedActionToString(habit.actionType) << "\""
            << ",\"frequency\":" << habit.frequency
            << ",\"success_rate\":" << habit.successRate
            << ",\"strength\":" << habit.strength
            << "}";
    }
    oss << "]";

    oss << "}";
    return oss.str();
}

} // namespace neuromem
