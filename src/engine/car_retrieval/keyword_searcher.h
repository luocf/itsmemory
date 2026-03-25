#pragma once

#include <memory>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Forward declarations for multi-modal store references
class ConversationMemoryStore;
class VisualMemoryStore;

// Keyword search result
struct KeywordMatch {
    EmuId emuId;
    float score = 0.0f; // BM25-like relevance score
    std::string matchedSnippet;
    Strength engramStrength = 0.0f;
};

// Multi-modal keyword search result (v3.1)
// Extends KeywordMatch with source type information for fusion ranking
struct MultiModalKeywordMatch {
    std::string memoryId;
    ExtendedMemorySourceType sourceType = ExtendedMemorySourceType::EMU;
    float score = 0.0f;
    std::string matchedSnippet;
    Strength engramStrength = 0.0f;
    Timestamp timestamp;
};

// Keyword Searcher - SQLite FTS5 based full-text search
// Retrieval latency target: <5ms
class KeywordSearcher {
public:
    explicit KeywordSearcher(const Config& config);
    ~KeywordSearcher();

    // Initialize FTS5 index (creates virtual table if not exists)
    ErrorCode initialize(const std::string& dbPath);

    // Index an EMU's text content
    ErrorCode indexEmu(const EmuId& emuId, const std::string& rawText,
                        const std::string& actionType, const std::string& geoCluster,
                        Strength strength);

    // Remove EMU from index
    ErrorCode removeEmu(const EmuId& emuId);

    // Clear all EMUs from index (for testing/trip reset)
    ErrorCode clearAllEmus();

    // Search by keyword query (EMU-only, original interface)
    std::vector<KeywordMatch> search(const std::string& query,
                                      int32_t maxResults = 10) const;

    // Update strength for indexed EMU
    ErrorCode updateStrength(const EmuId& emuId, Strength newStrength);

    // Get index size
    int64_t size() const;

    // Rebuild index
    ErrorCode rebuild();

    // Release SQLite page-cache memory back to the OS.
    void shrinkMemory();

    // Checkpoint the WAL to merge pending writes into the main database
    // file.  This eliminates WAL-scan overhead for subsequent readers
    // and prevents WAL lock contention under high concurrency.
    void checkpoint();

    // Close and cleanup
    void close();

    // ── v3.1: Multi-modal search ──────────────────────────────────

    // Set references to conversation and visual memory stores for
    // cross-store FTS5 search.  Must be called after initialize().
    void setConversationStore(ConversationMemoryStore* store);
    void setVisualStore(VisualMemoryStore* store);

    // Search across EMU + conversation + visual FTS5 indexes.
    // Returns unified results sorted by score, with source type tags.
    // The userId is used to scope conversation/visual queries.
    std::vector<MultiModalKeywordMatch> searchMultiModal(
        const std::string& query,
        const std::string& userId,
        int32_t maxResults = 10) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    [[maybe_unused]] const Config& config_;

    // v3.1: weak references to multi-modal stores (not owned)
    ConversationMemoryStore* conversationStore_ = nullptr;
    VisualMemoryStore* visualStore_ = nullptr;
};

} // namespace neuromem
