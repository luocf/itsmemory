#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Conversation Memory Store — SQLite-backed persistence for dialog memories.
//
// Manages two tables:
//   - conversations: conversation metadata + summary + strength
//   - conversation_turns: individual dialog turns
//   - conversation_entities: extracted entities from dialog
//
// Provides full-text search via a dedicated FTS5 virtual table
// (conversation_fts) indexing dialog text, summaries, and entity values.
class ConversationMemoryStore {
public:
    explicit ConversationMemoryStore(const Config& config);
    ~ConversationMemoryStore();

    // Initialize database and create tables
    ErrorCode initialize(const std::string& dbPath);
    void shutdown();

    // ── CRUD operations ───────────────────────────────────────────

    // Save a new conversation (with turns and entities)
    ErrorCode saveConversation(const ConversationMemory& conversation);

    // Find conversation by ID
    std::optional<ConversationMemory> findById(const std::string& conversationId);

    // Find all conversations for a user, ordered by startTime desc
    std::vector<ConversationMemory> findByUser(const UserId& userId,
                                                int32_t maxResults = 50);

    // Find conversations within a time range
    std::vector<ConversationMemory> findByTimeRange(const UserId& userId,
                                                     Timestamp rangeStart,
                                                     Timestamp rangeEnd,
                                                     int32_t maxResults = 20);

    // Find conversations by trip chain
    std::vector<ConversationMemory> findByTrip(const TripChainId& tripId);

    // Update conversation (summary, strength, state)
    ErrorCode updateConversation(const ConversationMemory& conversation);

    // Append turns to an existing conversation
    ErrorCode appendTurns(const std::string& conversationId,
                           const std::vector<DialogTurn>& newTurns);

    // Remove a conversation and all its turns/entities
    ErrorCode removeConversation(const std::string& conversationId);

    // Remove all conversations for a user (GDPR)
    ErrorCode removeByUser(const UserId& userId);

    // ── Full-text search ──────────────────────────────────────────

    // Search dialog content by keyword query
    // Searches across: turn text, summary, entity values
    struct ConversationSearchResult {
        std::string conversationId;
        float score = 0.0f;
        std::string matchedSnippet;
        Strength engramStrength = 0.0f;
        Timestamp startTime;
    };

    std::vector<ConversationSearchResult> search(const std::string& query,
                                                  const UserId& userId,
                                                  int32_t maxResults = 10) const;

    // Search for conversations mentioning a specific entity
    std::vector<ConversationSearchResult> searchByEntity(
        const std::string& entityType,
        const std::string& entityValue,
        const UserId& userId,
        int32_t maxResults = 10) const;

    // ── Entity queries ────────────────────────────────────────────

    // Find all entities of a given type across conversations
    std::vector<ExtractedEntity> findEntitiesByType(const UserId& userId,
                                                     const std::string& entityType,
                                                     int32_t maxResults = 20) const;

    // Find entities related to a specific person (by FaceID)
    std::vector<ExtractedEntity> findEntitiesByPerson(const UserId& userId,
                                                       const std::string& faceId,
                                                       int32_t maxResults = 20) const;

    // ── Maintenance ───────────────────────────────────────────────

    // Get total conversation count for a user
    int64_t countByUser(const UserId& userId) const;

    // Get total conversation count across all users
    int64_t totalCount() const;

    // Decay strengths for old conversations
    ErrorCode decayStrengths(float decayDelta, int32_t olderThanDays);

    // Remove forgotten conversations (strength < threshold)
    ErrorCode removeForgotten(float strengthThreshold);

    // Checkpoint WAL
    void checkpoint();

    // Shrink memory
    void shrinkMemory();

private:
    ErrorCode createTables();
    ErrorCode createFtsIndex();

    // Serialize/deserialize helpers
    static std::string serializeTimestamp(Timestamp ts);
    static Timestamp deserializeTimestamp(const std::string& str);

    const Config& config_;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace neuromem
