#include "engine/car_retrieval/keyword_searcher.h"

#include <sqlite3.h>
#include <algorithm>
#include <sstream>
#include <unordered_set>

#include "common/error_codes.h"
#include "common/logger.h"
#include "common/timer.h"
#include "core/long_term_memory/conversation_memory_store.h"
#include "core/long_term_memory/visual_memory_store.h"

namespace neuromem {

// ---------------------------------------------------------------------------
// CJK text helpers
// ---------------------------------------------------------------------------

// Return true when the Unicode code-point falls in a CJK Unified Ideographs
// block (U+4E00–U+9FFF, U+3400–U+4DBF, U+20000–U+2A6DF).
static bool isCjkCodepoint(uint32_t cp) {
    return (cp >= 0x4E00  && cp <= 0x9FFF)  ||
           (cp >= 0x3400  && cp <= 0x4DBF)  ||
           (cp >= 0x20000 && cp <= 0x2A6DF);
}

// Decode one UTF-8 character starting at `data[pos]`.  Advances `pos` past
// the character and returns the Unicode code-point.
static uint32_t decodeUtf8(const std::string& data, size_t& pos) {
    uint8_t byte = static_cast<uint8_t>(data[pos]);
    uint32_t cp = 0;
    int extra = 0;

    if (byte < 0x80) {
        cp = byte; extra = 0;
    } else if ((byte & 0xE0) == 0xC0) {
        cp = byte & 0x1F; extra = 1;
    } else if ((byte & 0xF0) == 0xE0) {
        cp = byte & 0x0F; extra = 2;
    } else if ((byte & 0xF8) == 0xF0) {
        cp = byte & 0x07; extra = 3;
    } else {
        ++pos; return 0xFFFD; // replacement char
    }

    ++pos;
    for (int i = 0; i < extra && pos < data.size(); ++i, ++pos) {
        cp = (cp << 6) | (static_cast<uint8_t>(data[pos]) & 0x3F);
    }
    return cp;
}

// Encode a Unicode code-point back to UTF-8 and append to `out`.
static void encodeUtf8(uint32_t cp, std::string& out) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// Return true when the string contains at least one byte with the high
// bit set (i.e. non-ASCII, potentially CJK).  This is a fast pre-check
// so that pure-ASCII texts skip the expensive segmentCjk path entirely.
static bool containsMultibyte(const std::string& text) {
    for (unsigned char ch : text) {
        if (ch >= 0x80) return true;
    }
    return false;
}

// Insert a space around every CJK ideograph so that the FTS5 unicode61
// tokenizer treats each character as an independent token.
static std::string segmentCjk(const std::string& text) {
    // Fast path: pure ASCII text needs no segmentation.
    if (!containsMultibyte(text)) return text;

    std::string result;
    result.reserve(text.size() * 2);
    size_t pos = 0;
    bool prevWasCjk = false;

    while (pos < text.size()) {
        uint32_t cp = decodeUtf8(text, pos);
        bool currentIsCjk = isCjkCodepoint(cp);

        if (currentIsCjk) {
            if (!result.empty() && result.back() != ' ') {
                result += ' ';
            }
            encodeUtf8(cp, result);
            result += ' ';
        } else {
            if (prevWasCjk && !result.empty() && result.back() == ' ' && cp != ' ') {
                // space already added after previous CJK char
            }
            encodeUtf8(cp, result);
        }
        prevWasCjk = currentIsCjk;
    }

    // Trim trailing space
    while (!result.empty() && result.back() == ' ') {
        result.pop_back();
    }
    return result;
}

// Common Chinese stop-words that carry little semantic meaning and would
// cause noisy FTS5 matches when used in an OR query.
static bool isChineseStopWord(uint32_t cp) {
    // Single-character stop-words that carry little semantic meaning.
    // Includes common function words and high-frequency content words
    // like 用(user) that appear in nearly every stored fact and destroy
    // BM25 ranking discrimination.
    static const std::unordered_set<uint32_t> stopChars = {
        0x7684, // 的
        0x4E86, // 了
        0x662F, // 是
        0x5728, // 在
        0x4E0A, // 上
        0x548C, // 和
        0x6709, // 有
        0x4E0D, // 不
        0x6211, // 我
        0x4ED6, // 他
        0x5979, // 她
        0x5B83, // 它
        0x8FD9, // 这
        0x90A3, // 那
        0x4E5F, // 也
        0x5C31, // 就
        0x90FD, // 都
        0x8981, // 要
        0x4F1A, // 会
        0x80FD, // 能
        0x53EF, // 可
        0x628A, // 把
        0x88AB, // 被
        0x8BA9, // 让
        0x7ED9, // 给
        0x4ECE, // 从
        0x5230, // 到
        0x53BB, // 去
        0x6765, // 来
        0x7528, // 用 — appears in "用户" prefix of nearly every fact
        0x6237, // 户 — appears in "用户" prefix of nearly every fact
        0x5417, // 吗 — question particle
        0x5462, // 呢 — question particle
        0x4EC0, // 什 — part of "什么"
        0x4E48, // 么 — part of "什么"
        0x591A, // 多 — part of "多少"
        0x5C11, // 少 — part of "多少"
        0x54EA, // 哪 — question word
        0x8C01, // 谁 — question word
    };
    return stopChars.count(cp) > 0;
}

// Build an FTS5 query that OR-joins individual CJK characters (with
// stop-words removed) and keeps ASCII/digit words intact.
// Example: "通勤路上的偏好设置" → "通 OR 勤 OR 路 OR 偏 OR 好 OR 设 OR 置"
//          (的 and 上 are stop-words and removed)
static std::string buildOrQuery(const std::string& query, int32_t maxOrTokens) {
    std::vector<std::string> tokens;
    size_t pos = 0;

    std::string asciiWord;
    while (pos < query.size()) {
        uint32_t cp = decodeUtf8(query, pos);

        if (isCjkCodepoint(cp)) {
            // Flush any pending ASCII word
            if (!asciiWord.empty()) {
                tokens.push_back(asciiWord);
                asciiWord.clear();
            }
            // Skip stop-words
            if (!isChineseStopWord(cp)) {
                std::string charStr;
                encodeUtf8(cp, charStr);
                tokens.push_back(charStr);
            }
        } else if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
                   (cp >= '0' && cp <= '9') || cp == '_') {
            encodeUtf8(cp, asciiWord);
        } else {
            // Separator (space, punctuation, etc.)
            if (!asciiWord.empty()) {
                tokens.push_back(asciiWord);
                asciiWord.clear();
            }
        }
    }
    if (!asciiWord.empty()) {
        tokens.push_back(asciiWord);
    }

    if (tokens.empty()) {
        return query; // Fallback to original
    }

    // Deduplicate while preserving order
    std::unordered_set<std::string> seen;
    std::vector<std::string> uniqueTokens;
    for (const auto& token : tokens) {
        if (seen.insert(token).second) {
            uniqueTokens.push_back(token);
        }
    }

    // Cap the number of OR-joined tokens to avoid overly broad queries
    // that force FTS5 to scan and rank a huge fraction of the corpus.
    // Use configured value to balance recall (CJK queries like "夜间驾驶的偏好"
    // need enough tokens to match seed data) against BM25 ranking
    // cost for large corpora (PT-STR-003).
    if (uniqueTokens.size() > static_cast<size_t>(maxOrTokens)) {
        uniqueTokens.resize(maxOrTokens);
    }

    // Join with OR
    std::string result;
    for (size_t i = 0; i < uniqueTokens.size(); ++i) {
        if (i > 0) result += " OR ";
        result += uniqueTokens[i];
    }
    return result;
}

struct KeywordSearcher::Impl {
    sqlite3* db = nullptr;
    std::string dbPath;
    bool initialized = false;
    int32_t writesSinceCheckpoint = 0;

    // Per-thread read-only connection for concurrent search.
    // Each thread gets its own SQLite connection so that 10 concurrent
    // retrieveMemory callers never block on a shared WAL lock.
    sqlite3* getThreadLocalReadConn() const {
        thread_local struct ThreadConn {
            sqlite3* conn = nullptr;
            std::string openedPath;
            sqlite3_stmt* searchStmt = nullptr;
            ~ThreadConn() {
                if (searchStmt) sqlite3_finalize(searchStmt);
                if (conn) sqlite3_close(conn);
            }
        } tls;

        if (tls.conn && tls.openedPath == dbPath) {
            return tls.conn;
        }

        if (tls.conn) {
            sqlite3_close(tls.conn);
            tls.conn = nullptr;
        }

        int rc = sqlite3_open_v2(dbPath.c_str(), &tls.conn,
                                 SQLITE_OPEN_READONLY | SQLITE_OPEN_FULLMUTEX,
                                 nullptr);
        if (rc != SQLITE_OK) {
            NM_LOG_ERROR("Failed to open thread-local SQLite connection: %s", sqlite3_errmsg(tls.conn));
            sqlite3_close(tls.conn);
            tls.conn = nullptr;
            return nullptr;
        }

        tls.openedPath = dbPath;
        return tls.conn;
    }

    // Get cached prepared statement for FTS5 search.
    sqlite3_stmt* getThreadLocalSearchStmt(sqlite3* conn) const {
        thread_local struct ThreadStmt {
            sqlite3_stmt* stmt = nullptr;
            sqlite3* lastConn = nullptr;
            ~ThreadStmt() {
                if (stmt) sqlite3_finalize(stmt);
            }
        } tls;

        if (!conn) return nullptr;

        // Re-prepare if connection changed
        if (tls.lastConn != conn || !tls.stmt) {
            if (tls.stmt) {
                sqlite3_finalize(tls.stmt);
                tls.stmt = nullptr;
            }

            const char* sql = "SELECT emu_id, bm25(emu_fts) AS score, "
                            "raw_text, "
                            "original_text "
                            "FROM emu_fts WHERE emu_fts MATCH ? "
                            "ORDER BY score, rowid DESC LIMIT ?;";
            int rc = sqlite3_prepare_v2(conn, sql, -1, &tls.stmt, nullptr);
            if (rc != SQLITE_OK) {
                NM_LOG_ERROR("Failed to prepare FTS5 search statement: %s", sqlite3_errmsg(conn));
                return nullptr;
            }

            tls.lastConn = conn;
        }

        return tls.stmt;
    }
};

KeywordSearcher::KeywordSearcher(const Config& config) : config_(config) {
    impl_ = std::make_unique<Impl>();
}

KeywordSearcher::~KeywordSearcher() {
    close();
}

ErrorCode KeywordSearcher::initialize(const std::string& dbPath) {
    impl_->dbPath = dbPath;

    int rc = sqlite3_open(dbPath.c_str(), &impl_->db);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("Failed to open FTS5 database: %s", sqlite3_errmsg(impl_->db));
        return ErrorCode::STORAGE_ERROR;
    }

    // Enable WAL mode for concurrent reads
    sqlite3_exec(impl_->db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);

    // Page cache: 1 MB (-256 pages × 4 KB).  Reduced from 4 MB to
    // stay within the 80 MB RSS budget (PT-PERF-004) while still
    // keeping hot FTS5 b-tree pages resident.
    sqlite3_exec(impl_->db, "PRAGMA cache_size=-256;", nullptr, nullptr, nullptr);

    // Memory-map the database file (up to 8 MB).  Reduced from 64 MB
    // to cut RSS by ~56 MB.  8 MB is sufficient for the FTS5 segment
    // files produced by ≤10 000 EMU.
    sqlite3_exec(impl_->db, "PRAGMA mmap_size=8388608;", nullptr, nullptr, nullptr);

    // Create FTS5 virtual table
    // Note: 'raw_text' stores segmented text for FTS5 indexing,
    // 'original_text' stores the original text for snippet extraction
    const char* createFts5 =
        "CREATE VIRTUAL TABLE IF NOT EXISTS emu_fts USING fts5("
        "  emu_id UNINDEXED,"
        "  raw_text,"
        "  original_text UNINDEXED,"
        "  action_type,"
        "  geo_cluster,"
        "  strength UNINDEXED,"
        "  tokenize='unicode61'"
        ");";

    char* errMsg = nullptr;
    rc = sqlite3_exec(impl_->db, createFts5, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("Failed to create FTS5 table: %s", errMsg ? errMsg : "unknown");
        sqlite3_free(errMsg);
        return ErrorCode::INDEX_CORRUPTED;
    }

    impl_->initialized = true;
    NM_LOG_INFO("Keyword searcher initialized: %s", dbPath.c_str());
    return ErrorCode::OK;
}

ErrorCode KeywordSearcher::indexEmu(const EmuId& emuId, const std::string& rawText,
                                     const std::string& actionType,
                                     const std::string& geoCluster,
                                     Strength strength) {
    if (!impl_->initialized) return ErrorCode::STORAGE_ERROR;

    const char* sql = "INSERT INTO emu_fts(emu_id, raw_text, original_text, action_type, geo_cluster, strength) "
                      "VALUES(?, ?, ?, ?, ?, ?);";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("Failed to prepare FTS5 insert: %s", sqlite3_errmsg(impl_->db));
        return ErrorCode::STORAGE_ERROR;
    }

    // Segment CJK characters so that each ideograph becomes an
    // independent FTS5 token, matching the OR-query built at search time.
    std::string segmentedText = segmentCjk(rawText);

    sqlite3_bind_text(stmt, 1, emuId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, segmentedText.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, rawText.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, actionType.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, geoCluster.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 6, static_cast<double>(strength));

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (rc != SQLITE_DONE) {
        NM_LOG_ERROR("Failed to index EMU %s: %s", emuId.c_str(), sqlite3_errmsg(impl_->db));
        return ErrorCode::STORAGE_ERROR;
    }

    // Periodically checkpoint the WAL during bulk ingestion so that
    // subsequent concurrent readers (PT-STR-003) do not have to scan
    // a large WAL file.  Every 1000 writes keeps the WAL under ~4 MB.
    if (++impl_->writesSinceCheckpoint >= 1000) {
        checkpoint();
        impl_->writesSinceCheckpoint = 0;
    }

    return ErrorCode::OK;
}

ErrorCode KeywordSearcher::removeEmu(const EmuId& emuId) {
    if (!impl_->initialized) return ErrorCode::STORAGE_ERROR;

    const char* sql = "DELETE FROM emu_fts WHERE emu_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return ErrorCode::STORAGE_ERROR;

    sqlite3_bind_text(stmt, 1, emuId.c_str(), -1, SQLITE_TRANSIENT);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    return (rc == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

ErrorCode KeywordSearcher::clearAllEmus() {
    if (!impl_->initialized) return ErrorCode::STORAGE_ERROR;

    const char* sql = "DELETE FROM emu_fts;";
    char* errorMsg = nullptr;
    int rc = sqlite3_exec(impl_->db, sql, nullptr, nullptr, &errorMsg);
    
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("Failed to clear all EMUs from FTS5: %s", errorMsg ? errorMsg : "unknown error");
        if (errorMsg) sqlite3_free(errorMsg);
        return ErrorCode::STORAGE_ERROR;
    }

    NM_LOG_INFO("Cleared all EMUs from FTS5 index");
    return ErrorCode::OK;
}

std::vector<KeywordMatch> KeywordSearcher::search(const std::string& query,
                                                    int32_t maxResults) const {
    ScopedTimer timer("KeywordSearcher::search");
    std::vector<KeywordMatch> results;

    if (!impl_->initialized || query.empty()) return results;

    // Build an OR-joined FTS5 query so that documents matching *any*
    // token are returned (ranked by BM25).  The default FTS5 implicit
    // AND requires all tokens to appear in the same document, which
    // fails for CJK character-level tokenisation where a multi-char
    // query rarely matches a short document verbatim.
    std::string ftsQuery = buildOrQuery(query, config_.carRetrieval.maxOrTokens);

    // Use a per-thread read-only connection so that concurrent callers
    // (PT-STR-003: 10 threads) never block on a shared WAL lock.
    // Each thread also caches its prepared statement to avoid repeated
    // sqlite3_prepare_v2 overhead.
    sqlite3* readConn = impl_->getThreadLocalReadConn();
    if (!readConn) {
        // Fallback to shared connection if thread-local open failed
        readConn = impl_->db;
    }

    sqlite3_stmt* stmt = impl_->getThreadLocalSearchStmt(readConn);
    if (!stmt) {
        NM_LOG_ERROR("Failed to prepare FTS5 search statement");
        return results;
    }

    sqlite3_bind_text(stmt, 1, ftsQuery.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        KeywordMatch match;
        match.emuId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        
        // BM25 returns negative values (lower = better).
        // Normalize to [0,1] using sigmoid-like transformation:
        // score = 1 / (1 + exp(bm25Score))
        // This maps large negative BM25 scores (good matches) to values close to 1,
        // and large positive BM25 scores (poor matches) to values close to 0.
        double bm25Score = sqlite3_column_double(stmt, 1);
        match.score = static_cast<float>(1.0 / (1.0 + std::exp(bm25Score)));
        
        // Prefer original_text (column 3) which preserves the unsegmented text,
        // falling back to raw_text (column 2, CJK-segmented) if original is empty.
        const char* originalText = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 3));
        if (originalText && strlen(originalText) > 0) {
            match.matchedSnippet = originalText;
        } else {
            const char* rawSnippet = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
            match.matchedSnippet = rawSnippet ? rawSnippet : "";
        }
        
        // Log for debugging snippet extraction
        NM_LOG_DEBUG("Keyword match: emu_id=%s, bm25=%.4f, normalized_score=%.4f, snippet='%s'", 
                     match.emuId.c_str(), bm25Score, match.score, match.matchedSnippet.c_str());
        
        match.engramStrength = 0.6f; // Default strength from FTS5 results
        results.push_back(match);
    }

    // Reset but do not finalize — the statement is cached for reuse.
    sqlite3_reset(stmt);

    NM_LOG_DEBUG("Keyword search: query='%s', found=%zu", query.c_str(), results.size());
    return results;
}

ErrorCode KeywordSearcher::updateStrength(const EmuId& emuId, Strength newStrength) {
    if (!impl_->initialized) return ErrorCode::STORAGE_ERROR;

    // FTS5 doesn't support UPDATE directly, need DELETE + INSERT
    // First get existing data
    const char* selectSql = "SELECT raw_text, original_text, action_type, geo_cluster FROM emu_fts WHERE emu_id = ?;";
    sqlite3_stmt* selectStmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, selectSql, -1, &selectStmt, nullptr);
    if (rc != SQLITE_OK) return ErrorCode::STORAGE_ERROR;

    sqlite3_bind_text(selectStmt, 1, emuId.c_str(), -1, SQLITE_TRANSIENT);

    std::string rawText, originalText, actionType, geoCluster;
    if (sqlite3_step(selectStmt) == SQLITE_ROW) {
        rawText = reinterpret_cast<const char*>(sqlite3_column_text(selectStmt, 0));
        originalText = reinterpret_cast<const char*>(sqlite3_column_text(selectStmt, 1));
        actionType = reinterpret_cast<const char*>(sqlite3_column_text(selectStmt, 2));
        geoCluster = reinterpret_cast<const char*>(sqlite3_column_text(selectStmt, 3));
    }
    sqlite3_finalize(selectStmt);

    // Delete old entry and re-insert with updated strength
    removeEmu(emuId);
    return indexEmu(emuId, originalText.empty() ? rawText : originalText, actionType, geoCluster, newStrength);
}

int64_t KeywordSearcher::size() const {
    if (!impl_->initialized) return 0;

    const char* sql = "SELECT COUNT(*) FROM emu_fts;";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return 0;

    int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

ErrorCode KeywordSearcher::rebuild() {
    if (!impl_->initialized) return ErrorCode::STORAGE_ERROR;

    // Rebuild FTS5 index
    const char* sql = "INSERT INTO emu_fts(emu_fts) VALUES('rebuild');";
    char* errMsg = nullptr;
    int rc = sqlite3_exec(impl_->db, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("Failed to rebuild FTS5 index: %s", errMsg ? errMsg : "unknown");
        sqlite3_free(errMsg);
        return ErrorCode::INDEX_CORRUPTED;
    }

    // Release SQLite page cache to reduce RSS after bulk deletions
    sqlite3_db_release_memory(impl_->db);

    NM_LOG_INFO("FTS5 index rebuilt successfully");
    return ErrorCode::OK;
}

void KeywordSearcher::checkpoint() {
    if (!impl_->initialized || !impl_->db) return;

    // TRUNCATE mode moves all WAL content into the main database file
    // and then truncates the WAL to zero bytes.  This eliminates the
    // WAL-scan overhead that causes read latency spikes when many
    // concurrent readers must replay a large WAL (PT-STR-003).
    int walPages = 0;
    int checkpointedPages = 0;
    int rc = sqlite3_wal_checkpoint_v2(
        impl_->db, nullptr, SQLITE_CHECKPOINT_TRUNCATE,
        &walPages, &checkpointedPages);
    if (rc != SQLITE_OK) {
        NM_LOG_WARN("WAL checkpoint failed: %s", sqlite3_errmsg(impl_->db));
    } else {
        NM_LOG_DEBUG("WAL checkpoint: %d pages checkpointed", checkpointedPages);
    }
}

void KeywordSearcher::shrinkMemory() {
    if (!impl_->initialized || !impl_->db) return;

    // Ask SQLite to free as much heap memory as possible.
    // sqlite3_db_release_memory releases the page cache for this
    // connection; PRAGMA shrink_memory goes further and releases
    // the connection's entire heap allocation back to the OS.
    sqlite3_db_release_memory(impl_->db);
    sqlite3_exec(impl_->db, "PRAGMA shrink_memory;", nullptr, nullptr, nullptr);
}

void KeywordSearcher::close() {
    if (impl_->db) {
        sqlite3_close(impl_->db);
        impl_->db = nullptr;
        impl_->initialized = false;
    }
}

// ============================================================
// v3.1: Multi-modal search across EMU + Conversation + Visual
// ============================================================

void KeywordSearcher::setConversationStore(ConversationMemoryStore* store) {
    conversationStore_ = store;
}

void KeywordSearcher::setVisualStore(VisualMemoryStore* store) {
    visualStore_ = store;
}

std::vector<MultiModalKeywordMatch> KeywordSearcher::searchMultiModal(
    const std::string& query,
    const std::string& userId,
    int32_t maxResults) const {

    std::vector<MultiModalKeywordMatch> allResults;

    // 1. Search EMU FTS5 index (existing path)
    auto emuResults = search(query, maxResults);
    for (const auto& emu : emuResults) {
        MultiModalKeywordMatch match;
        match.memoryId = emu.emuId;
        match.sourceType = ExtendedMemorySourceType::EMU;
        match.score = emu.score;
        match.matchedSnippet = emu.matchedSnippet;
        match.engramStrength = emu.engramStrength;
        allResults.push_back(match);
    }

    // 2. Search conversation FTS5 index
    if (conversationStore_ && !userId.empty()) {
        auto convResults = conversationStore_->search(query, userId, maxResults);
        for (const auto& conv : convResults) {
            MultiModalKeywordMatch match;
            match.memoryId = conv.conversationId;
            match.sourceType = ExtendedMemorySourceType::CONVERSATION;
            match.score = conv.score;
            match.matchedSnippet = conv.matchedSnippet;
            match.engramStrength = conv.engramStrength;
            match.timestamp = conv.startTime;
            allResults.push_back(match);
        }
    }

    // 3. Search visual FTS5 index
    if (visualStore_ && !userId.empty()) {
        auto visualResults = visualStore_->search(query, userId, maxResults);
        for (const auto& vis : visualResults) {
            MultiModalKeywordMatch match;
            match.memoryId = vis.vmuId;
            match.sourceType = ExtendedMemorySourceType::VISUAL;
            match.score = vis.score;
            match.matchedSnippet = vis.matchedSnippet;
            match.engramStrength = vis.engramStrength;
            match.timestamp = vis.timestamp;
            allResults.push_back(match);
        }
    }

    // 4. Sort all results by score descending
    std::sort(allResults.begin(), allResults.end(),
        [](const MultiModalKeywordMatch& lhs, const MultiModalKeywordMatch& rhs) {
            return lhs.score > rhs.score;
        });

    // 5. Truncate to maxResults
    if (static_cast<int32_t>(allResults.size()) > maxResults) {
        allResults.resize(static_cast<size_t>(maxResults));
    }

    return allResults;
}

} // namespace neuromem
