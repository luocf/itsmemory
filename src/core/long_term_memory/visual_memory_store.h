#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Visual Memory Store — SQLite-backed persistence for visual perception records.
//
// Manages tables:
//   - visual_memories: core VMU metadata + type-specific JSON payload
//   - visual_objects: denormalized object placement details (for fast recall)
//   - visual_fts: FTS5 index over object names, locations, activity descriptions
class VisualMemoryStore {
public:
    explicit VisualMemoryStore(const Config& config);
    ~VisualMemoryStore();

    ErrorCode initialize(const std::string& dbPath);
    void shutdown();

    // ── CRUD ──────────────────────────────────────────────────────

    ErrorCode saveVisualMemory(const VisualMemoryUnit& vmu);
    std::optional<VisualMemoryUnit> findById(const std::string& vmuId);
    std::vector<VisualMemoryUnit> findByUser(const UserId& userId, int32_t maxResults = 50);
    std::vector<VisualMemoryUnit> findByType(const UserId& userId,
                                              VisualEventType type,
                                              int32_t maxResults = 20);
    std::vector<VisualMemoryUnit> findByTimeRange(const UserId& userId,
                                                    Timestamp rangeStart,
                                                    Timestamp rangeEnd,
                                                    int32_t maxResults = 20);
    ErrorCode updateVisualMemory(const VisualMemoryUnit& vmu);
    ErrorCode removeVisualMemory(const std::string& vmuId);
    ErrorCode removeByUser(const UserId& userId);

    // ── Object recall queries ─────────────────────────────────────

    // Find where an object was last placed ("墨镜放哪了")
    std::vector<VisualMemoryUnit> findObjectByName(const UserId& userId,
                                                     const std::string& objectName,
                                                     int32_t maxResults = 5);

    // Find objects associated with a person (by FaceID)
    std::vector<VisualMemoryUnit> findObjectsByPerson(const UserId& userId,
                                                        const std::string& faceId,
                                                        int32_t maxResults = 10);

    // ── Activity queries ──────────────────────────────────────────

    // Find cabin activities for a person ("宝宝今天玩手机了吗")
    std::vector<VisualMemoryUnit> findActivitiesByPerson(const UserId& userId,
                                                           const std::string& faceId,
                                                           int32_t maxResults = 10);

    // ── Parking queries ───────────────────────────────────────────

    // Find recent parking events ("车停哪了")
    std::vector<VisualMemoryUnit> findRecentParking(const UserId& userId,
                                                      int32_t maxResults = 3);

    // ── Traffic queries ───────────────────────────────────────────

    // Find traffic events near a location
    std::vector<VisualMemoryUnit> findTrafficNearLocation(const UserId& userId,
                                                            double latitude,
                                                            double longitude,
                                                            double radiusKm = 1.0,
                                                            int32_t maxResults = 10);

    // ── Full-text search ──────────────────────────────────────────

    struct VisualSearchResult {
        std::string vmuId;
        float score = 0.0f;
        std::string matchedSnippet;
        VisualEventType visualType = VisualEventType::UNKNOWN;
        Strength engramStrength = 0.0f;
        Timestamp timestamp;
    };

    std::vector<VisualSearchResult> search(const std::string& query,
                                            const UserId& userId,
                                            int32_t maxResults = 10) const;

    // ── Maintenance ───────────────────────────────────────────────

    int64_t countByUser(const UserId& userId) const;
    int64_t totalCount() const;
    ErrorCode decayStrengths(float decayDelta, int32_t olderThanDays);
    ErrorCode removeForgotten(float strengthThreshold);
    ErrorCode removeExpired();
    void checkpoint();
    void shrinkMemory();

    // Serialization helpers (public for use by free helper functions)
    static std::string serializeTimestamp(Timestamp ts);
    static Timestamp deserializeTimestamp(const std::string& str);
    static std::string serializeObjectInfo(const VisualObjectInfo& info);
    static VisualObjectInfo deserializeObjectInfo(const std::string& json);
    static std::string serializeActivityInfo(const VisualActivityInfo& info);
    static VisualActivityInfo deserializeActivityInfo(const std::string& json);
    static std::string serializeTrafficInfo(const VisualTrafficInfo& info);
    static VisualTrafficInfo deserializeTrafficInfo(const std::string& json);
    static std::string serializeParkingInfo(const VisualParkingInfo& info);
    static VisualParkingInfo deserializeParkingInfo(const std::string& json);

private:
    ErrorCode createTables();
    ErrorCode createFtsIndex();

    const Config& config_;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace neuromem
