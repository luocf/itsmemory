#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "engine/engram_lifecycle/smk_builder.h"

namespace neuromem {

// Skill Store - manages procedural memory (skill prototypes)
class SkillStore {
public:
    explicit SkillStore(const Config& config);
    ~SkillStore();

    ErrorCode initialize();
    void shutdown();

    // CRUD
    ErrorCode save(const SkillPrototype& skill);
    std::optional<SkillPrototype> findById(const SkillId& skillId);
    std::optional<SkillPrototype> findByFingerprint(const Fingerprint& fingerprint);
    std::vector<SkillPrototype> findByUser(const UserIdHash& userIdHash);
    std::vector<SkillPrototype> findAll();
    ErrorCode update(const SkillPrototype& skill);
    ErrorCode remove(const SkillId& skillId);
    ErrorCode removeByUser(const UserIdHash& userIdHash);

    // Matching
    std::optional<SkillPrototype> matchTrigger(const Fingerprint& fingerprint,
                                                float minConfidence = 0.9f);

    // Updates
    ErrorCode incrementInvocation(const SkillId& skillId);
    ErrorCode updateConfidence(const SkillId& skillId, Confidence newConfidence);
    int64_t totalCount();

private:
    ErrorCode createTables();
    SkillPrototype rowToSkill(void* statement);

    const Config& config_;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace neuromem
