#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// Fingerprint match result
struct FingerprintMatch {
    EmuId emuId;
    Fingerprint fingerprint;
    float score = 1.0f; // Exact match = 1.0, fuzzy < 1.0
    Strength engramStrength = 0.0f;
    bool isExactMatch = true;
    UserId userId;  // For user isolation
};

// Fingerprint segment for multi-dimensional matching
// Format: "{action}:{timeBin}:{location}:{mood}:{tempZone}:{passengerBand}"
struct FingerprintSegments {
    std::string actionType;
    std::string timeBin;
    std::string locationCluster;
    std::string moodCategory;
    std::string temperatureZone;  // "cold"/"mild"/"warm"/"hot"
    std::string passengerBand;    // "solo"/"pair"/"group"/"crowd"

    // Build full fingerprint string from segments
    Fingerprint toFingerprint() const;

    // Parse fingerprint string into segments
    static FingerprintSegments fromFingerprint(const Fingerprint& fp);

    // Count matching segments between two fingerprints
    int32_t countMatchingSegments(const FingerprintSegments& other) const;

    // Total number of segments
    static constexpr int32_t TOTAL_SEGMENTS = 6;
};

// Fingerprint Matcher - O(1) hash-based exact matching + fuzzy matching
// Enhanced with: multi-dimensional fingerprints, user isolation, fuzzy prefix matching
// Retrieval latency target: <1ms (exact), <5ms (fuzzy)
class FingerprintMatcher {
public:
    explicit FingerprintMatcher(const Config& config);

    // Add EMU fingerprint to index
    void addFingerprint(const Fingerprint& fingerprint, const EmuId& emuId,
                         Strength strength);

    // Add EMU fingerprint with user isolation
    void addFingerprintForUser(const Fingerprint& fingerprint, const EmuId& emuId,
                                Strength strength, const UserId& userId);

    // Remove fingerprint entry
    void removeFingerprint(const Fingerprint& fingerprint, const EmuId& emuId);

    // Exact match fingerprint, returns all EMUs with matching fingerprint
    std::vector<FingerprintMatch> match(const Fingerprint& queryFingerprint,
                                         int32_t maxResults = 10) const;

    // Fuzzy match: find fingerprints that partially match (≥ minMatchSegments segments)
    std::vector<FingerprintMatch> fuzzyMatch(const Fingerprint& queryFingerprint,
                                              int32_t minMatchSegments = 4,
                                              int32_t maxResults = 10) const;

    // User-isolated match: only return results for a specific user
    std::vector<FingerprintMatch> matchForUser(const Fingerprint& queryFingerprint,
                                                const UserId& userId,
                                                int32_t maxResults = 10) const;

    // User-isolated fuzzy match
    std::vector<FingerprintMatch> fuzzyMatchForUser(const Fingerprint& queryFingerprint,
                                                     const UserId& userId,
                                                     int32_t minMatchSegments = 4,
                                                     int32_t maxResults = 10) const;

    // Update strength for an EMU
    void updateStrength(const EmuId& emuId, Strength newStrength);

    // Get index size
    size_t size() const;

    // Clear all entries
    void clear();

    // Rebuild index from EMU list
    void rebuild(const std::vector<EventMemoryUnit>& emus);

    // Generate enhanced fingerprint from context snapshot
    static Fingerprint generateEnhancedFingerprint(ParsedAction actionType,
                                                     const ContextSnapshot& context);

private:
    struct IndexEntry {
        EmuId emuId;
        Strength strength = 0.0f;
        UserId userId;
    };

    // Classify temperature into zones
    static std::string classifyTemperatureZone(float temperatureCelsius);

    // Classify passenger count into bands
    static std::string classifyPassengerBand(int32_t passengerCount);

    // Classify mood into category
    static std::string classifyMoodCategory(DriverMood mood);

    [[maybe_unused]] const Config& config_;
    // fingerprint → list of EMUs with that fingerprint
    std::unordered_map<Fingerprint, std::vector<IndexEntry>> index_;
    // emuId → fingerprint (reverse lookup)
    std::unordered_map<EmuId, Fingerprint> reverseIndex_;
    // userId → set of emuIds (user isolation index)
    std::unordered_map<UserId, std::vector<EmuId>> userIndex_;
};

} // namespace neuromem
