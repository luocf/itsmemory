#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// Query filter for EMU retrieval
struct EmuQueryFilter {
    std::optional<UserId> userId;
    std::optional<TripChainId> tripChainId;
    std::optional<Fingerprint> fingerprint;
    std::optional<ParsedAction> eventType;
    std::optional<MemoryState> state;
    std::optional<Timestamp> afterTimestamp;
    std::optional<Timestamp> beforeTimestamp;
    std::optional<float> minStrength;
    int32_t limit = 100;
    bool orderByStrengthDesc = true;
};

// EMU Store interface - manages episodic memory persistence
class EmuStore {
public:
    explicit EmuStore(const Config& config);
    ~EmuStore();

    // Lifecycle
    ErrorCode initialize();
    void shutdown();

    // CRUD operations
    ErrorCode save(const EventMemoryUnit& emu);
    ErrorCode saveBatch(const std::vector<EventMemoryUnit>& emus);
    std::optional<EventMemoryUnit> findById(const EmuId& emuId);
    std::vector<EventMemoryUnit> query(const EmuQueryFilter& filter);
    ErrorCode update(const EventMemoryUnit& emu);
    ErrorCode remove(const EmuId& emuId);
    ErrorCode removeBefore(Timestamp before);
    ErrorCode removeByUser(const UserIdHash& userIdHash);

    // Specialized queries
    std::vector<EventMemoryUnit> findByFingerprint(const Fingerprint& fingerprint, int32_t limit = 10);
    std::vector<EventMemoryUnit> findByTripChain(const TripChainId& tripChainId);
    std::vector<EventMemoryUnit> findByState(MemoryState state, int32_t limit = 100);
    std::vector<EventMemoryUnit> findDecayingMemories();
    std::vector<EventMemoryUnit> findConsolidationCandidates(int32_t minCount);
    int64_t countByFingerprint(const Fingerprint& fingerprint);
    int64_t totalCount();

    // State transitions
    ErrorCode updateState(const EmuId& emuId, MemoryState newState);
    ErrorCode updateStrength(const EmuId& emuId, Strength newStrength);
    ErrorCode updateStateAndStrength(const EmuId& emuId, MemoryState newState, Strength newStrength);

    // Bulk operations
    ErrorCode bulkUpdateStrength(const std::vector<EmuId>& emuIds, float strengthDelta);
    ErrorCode bulkUpdateState(const std::vector<EmuId>& emuIds, MemoryState newState);

private:
    ErrorCode createTables();
    ErrorCode createIndexes();
    // Soft migration: physical session_id column dual-written with trip_chain_id.
    ErrorCode ensureSessionIdDualWrite();
    EventMemoryUnit rowToEmu(void* statement);
    std::string serializeContextSnapshot(const ContextSnapshot& snapshot);
    ContextSnapshot deserializeContextSnapshot(const std::string& json);
    std::string serializeActionRecord(const ActionRecord& action);
    ActionRecord deserializeActionRecord(const std::string& json);

    const Config& config_;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace neuromem
