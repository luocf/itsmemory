#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/car_retrieval/fusion_ranker.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// Compressed context snippet for LLM consumption
struct CompressedSnippet {
    std::string content;
    std::string sourceId;
    MemorySourceType sourceType = MemorySourceType::EMU;
    float relevanceScore = 0.0f;
    TokenCount tokenCount = 0;
    Timestamp emuTimestamp;  // For temporal ordering in long conversations
};

// Context compression result
struct CompressedContext {
    std::vector<CompressedSnippet> snippets;
    TokenCount totalTokens = 0;
    TokenCount budgetTokens = 200;
    std::string assembledText;
    std::vector<EvidenceEntry> evidenceChain;
};

// Context Compressor - compresses retrieval results into token-budgeted context
// Target: Top-3 snippets within 200 tokens
class ContextCompressor {
public:
    explicit ContextCompressor(const Config& config);

    // Compress fused results into context within token budget
    CompressedContext compress(const std::vector<FusedResult>& fusedResults,
                                const std::vector<EventMemoryUnit>& emuLookup,
                                TokenCount tokenBudget = 200);

    // Build evidence chain from compressed context
    std::vector<EvidenceEntry> buildEvidenceChain(
        const std::vector<CompressedSnippet>& snippets) const;

private:
    CompressedSnippet createSnippet(const FusedResult& result,
                                     const EventMemoryUnit* emu) const;
    std::string truncateToTokenBudget(const std::string& text,
                                       TokenCount maxTokens) const;
    TokenCount estimateTokenCount(const std::string& text) const;
    std::string assembleContext(const std::vector<CompressedSnippet>& snippets) const;

    [[maybe_unused]] const Config& config_;
};

} // namespace neuromem
