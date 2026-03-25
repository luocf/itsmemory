#pragma once

#include <memory>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Vector search result
struct VectorMatch {
    EmuId emuId;
    float score = 0.0f;     // Cosine similarity [0,1]
    float distance = 0.0f;  // L2 distance
    Strength engramStrength = 0.0f;
};

// Vector Searcher - FAISS IVF-PQ based approximate nearest neighbor search
// 64-dimensional embeddings, retrieval latency target: <30ms
class VectorSearcher {
public:
    explicit VectorSearcher(const Config& config);
    ~VectorSearcher();

    // Initialize FAISS index
    ErrorCode initialize(const std::string& indexPath);

    // Add embedding to index
    ErrorCode addEmbedding(const EmuId& emuId, const std::vector<float>& embedding,
                            Strength strength);

    // Remove embedding from index (mark as deleted)
    ErrorCode removeEmbedding(const EmuId& emuId);

    // Search for nearest neighbors
    std::vector<VectorMatch> search(const std::vector<float>& queryEmbedding,
                                     int32_t maxResults = 10) const;

    // Update strength for an EMU
    ErrorCode updateStrength(const EmuId& emuId, Strength newStrength);

    // Get index size
    int64_t size() const;

    // Save index to disk
    ErrorCode save(const std::string& path) const;

    // Load index from disk
    ErrorCode load(const std::string& path);

    // Rebuild index from scratch
    ErrorCode rebuild(const std::vector<std::pair<EmuId, std::vector<float>>>& embeddings);

    // Compact index by physically removing deleted entries
    void compact();

    // Clear all entries
    void clear();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    [[maybe_unused]] const Config& config_;
};

} // namespace neuromem
