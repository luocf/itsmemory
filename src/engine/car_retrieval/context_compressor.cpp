#include "engine/car_retrieval/context_compressor.h"

#include <algorithm>
#include <sstream>

#include "common/logger.h"

namespace neuromem {

ContextCompressor::ContextCompressor(const Config& config) : config_(config) {}

CompressedContext ContextCompressor::compress(
    const std::vector<FusedResult>& fusedResults,
    const std::vector<EventMemoryUnit>& emuLookup,
    TokenCount tokenBudget) {

    CompressedContext context;
    context.budgetTokens = tokenBudget;

    // Build EMU lookup map
    std::unordered_map<EmuId, const EventMemoryUnit*> emuMap;
    for (const auto& emu : emuLookup) {
        emuMap[emu.emuId] = &emu;
    }

    // Create snippets from top results
    TokenCount remainingTokens = tokenBudget;

    for (const auto& result : fusedResults) {
        if (remainingTokens <= 0) break;

        const EventMemoryUnit* emu = nullptr;
        auto it = emuMap.find(result.emuId);
        if (it != emuMap.end()) {
            emu = it->second;
        }

        auto snippet = createSnippet(result, emu);

        // Truncate if exceeds remaining budget
        if (snippet.tokenCount > remainingTokens) {
            snippet.content = truncateToTokenBudget(snippet.content, remainingTokens);
            snippet.tokenCount = estimateTokenCount(snippet.content);
        }

        remainingTokens -= snippet.tokenCount;
        context.snippets.push_back(std::move(snippet));

        // Max 3 snippets
        if (context.snippets.size() >= 3) break;
    }

    // LoCoMo: sort snippets by timestamp for long-conversation coherence
    std::sort(context.snippets.begin(), context.snippets.end(),
              [](const CompressedSnippet& a, const CompressedSnippet& b) {
                  return a.emuTimestamp < b.emuTimestamp;
              });

    // Assemble final context text with temporal ordering
    context.assembledText = assembleContext(context.snippets);
    context.totalTokens = estimateTokenCount(context.assembledText);

    // Build evidence chain
    context.evidenceChain = buildEvidenceChain(context.snippets);

    NM_LOG_DEBUG("Context compressed: %zu snippets, %u/%u tokens",
                 context.snippets.size(), context.totalTokens, context.budgetTokens);

    return context;
}

std::vector<EvidenceEntry> ContextCompressor::buildEvidenceChain(
    const std::vector<CompressedSnippet>& snippets) const {

    std::vector<EvidenceEntry> chain;
    for (const auto& snippet : snippets) {
        EvidenceEntry entry;
        entry.sourceId = snippet.sourceId;
        entry.sourceType = snippet.sourceType;
        entry.supportCount = 1;
        entry.trustScore = snippet.relevanceScore;
        chain.push_back(entry);
    }
    return chain;
}

CompressedSnippet ContextCompressor::createSnippet(const FusedResult& result,
                                                     const EventMemoryUnit* emu) const {
    CompressedSnippet snippet;
    snippet.sourceId = result.emuId;
    snippet.sourceType = MemorySourceType::EMU;
    snippet.relevanceScore = result.fusedScore;

    if (emu) {
        // Build rich snippet from EMU data
        std::ostringstream content;

        // Action and raw text
        content << "[" << parsedActionToString(emu->eventType) << "] ";
        if (!emu->rawText.empty()) {
            content << emu->rawText;
        }

        // Context details
        content << " (";
        if (!emu->contextSnapshot.locationCluster.empty()) {
            content << "loc=" << emu->contextSnapshot.locationCluster << ", ";
        }

        static const std::string timeBinNames[] = {"凌晨", "上午", "下午", "傍晚"};
        int timeBinIdx = static_cast<int>(emu->contextSnapshot.timeBin);
        if (timeBinIdx >= 0 && timeBinIdx < 4) {
            content << "time=" << timeBinNames[timeBinIdx] << ", ";
        }

        content << "passengers=" << emu->contextSnapshot.passengerCount;
        content << ", strength=" << std::to_string(emu->engramStrength).substr(0, 4);
        content << ")";

        // Source reference
        content << " [src:" << emu->emuId << "]";

        snippet.content = content.str();
    } else if (!result.snippet.empty()) {
        // Use snippet from keyword search
        snippet.content = result.snippet + " [src:" + result.emuId + "]";
    } else {
        snippet.content = "[" + result.emuId + "] (score=" +
                          std::to_string(result.fusedScore).substr(0, 4) + ")";
    }

    snippet.tokenCount = estimateTokenCount(snippet.content);
    snippet.emuTimestamp = result.emuTimestamp;
    return snippet;
}

std::string ContextCompressor::truncateToTokenBudget(const std::string& text,
                                                       TokenCount maxTokens) const {
    // Estimate character budget from token budget
    size_t charBudget = static_cast<size_t>(maxTokens) * 3; // ~3 chars per token
    if (text.size() <= charBudget) return text;

    // Truncate with ellipsis
    return text.substr(0, charBudget - 3) + "...";
}

TokenCount ContextCompressor::estimateTokenCount(const std::string& text) const {
    // Rough estimation: ~3 characters per token for mixed CJK/ASCII
    return static_cast<TokenCount>(text.size() / 3 + 1);
}

std::string ContextCompressor::assembleContext(
    const std::vector<CompressedSnippet>& snippets) const {

    std::ostringstream assembled;
    assembled << "[Memory Context";
    if (snippets.size() > 1) {
        assembled << " (chronological)";
    }
    assembled << "] ";

    for (size_t i = 0; i < snippets.size(); ++i) {
        if (i > 0) assembled << " → ";  // Temporal flow indicator for coherence
        assembled << "(" << (i + 1) << ") " << snippets[i].content;
    }

    return assembled.str();
}

} // namespace neuromem
