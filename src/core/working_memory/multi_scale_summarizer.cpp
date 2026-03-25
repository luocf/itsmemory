#include "core/working_memory/multi_scale_summarizer.h"

#include <algorithm>
#include <sstream>

#include "common/logger.h"

namespace neuromem {

MultiScaleSummarizer::MultiScaleSummarizer(const Config& config) : config_(config) {}

WorkingMemoryContext MultiScaleSummarizer::buildContext(
    const FilteredUco& currentUco,
    const SnapshotManager& snapshotManager) {

    std::lock_guard<std::mutex> lock(mutex_);
    WorkingMemoryContext context;
    context.maxTokenBudget = static_cast<TokenCount>(config_.carRetrieval.maxContextTokens);

    // L1: Current round (full detail)
    context.currentRound = currentUco;

    // L2: Recent key events
    int32_t maxSummaryRounds = config_.workingMemory.maxRoundsSummary;
    int32_t startIdx = std::max(0, static_cast<int32_t>(roundHistory_.size()) - maxSummaryRounds);
    for (int32_t i = startIdx; i < static_cast<int32_t>(roundHistory_.size()); ++i) {
        context.recentRounds.push_back(roundHistory_[i]);
    }

    // L3: Topic summary from snapshot manager
    const auto& topicSummary = snapshotManager.getTopicSummary();
    context.topicSummary = topicSummary.topic;
    context.predictedIntent = topicSummary.predictedIntent;

    // Assemble context string
    context.assembledContext = assembleContextString(context);
    context.totalTokensUsed = estimateTokenCount(context.assembledContext);

    NM_LOG_DEBUG("Working memory context built: %u tokens, %zu recent rounds",
                 context.totalTokensUsed, context.recentRounds.size());

    return context;
}

void MultiScaleSummarizer::addRound(const FilteredUco& uco, bool userAccepted) {
    std::lock_guard<std::mutex> lock(mutex_);
    roundCounter_++;
    auto summary = createRoundSummary(uco, userAccepted);
    roundHistory_.push_back(summary);

    // Keep max 20 rounds in history
    while (roundHistory_.size() > 20) {
        roundHistory_.pop_front();
    }
}

int32_t MultiScaleSummarizer::getRoundCount() const {
    return roundCounter_;
}

void MultiScaleSummarizer::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    roundHistory_.clear();
    roundCounter_ = 0;
}

RoundSummary MultiScaleSummarizer::createRoundSummary(const FilteredUco& uco,
                                                       bool userAccepted) const {
    RoundSummary summary;
    summary.roundNumber = roundCounter_;
    summary.timestamp = uco.timestamp;
    summary.action = uco.parsedAction;
    summary.rawText = uco.rawText;
    summary.mood = uco.driverMood.value_or(DriverMood::NEUTRAL);
    summary.userAccepted = userAccepted;
    summary.keyEvent = summarizeAction(uco);
    return summary;
}

std::string MultiScaleSummarizer::assembleContextString(
    const WorkingMemoryContext& context) const {

    std::ostringstream assembled;
    TokenCount tokenBudget = context.maxTokenBudget;
    TokenCount tokensUsed = 0;

    // L3: Topic (cheapest, always include)
    std::string topicStr = "[Topic] " + context.topicSummary;
    if (!context.predictedIntent.empty()) {
        topicStr += " | Intent: " + context.predictedIntent;
    }
    tokensUsed += estimateTokenCount(topicStr);
    assembled << topicStr;

    // L2: Recent key events (medium cost)
    if (!context.recentRounds.empty()) {
        assembled << " | [Recent] ";
        for (const auto& round : context.recentRounds) {
            std::string roundStr = round.keyEvent;
            if (!round.userAccepted) {
                roundStr += "(rejected)";
            }
            TokenCount roundTokens = estimateTokenCount(roundStr);
            if (tokensUsed + roundTokens > tokenBudget - 50) break; // Reserve 50 for L1
            assembled << roundStr << "; ";
            tokensUsed += roundTokens;
        }
    }

    // L1: Current round (most detail, use remaining budget)
    if (context.currentRound) {
        assembled << " | [Current] "
                  << parsedActionToString(context.currentRound->parsedAction)
                  << ": " << context.currentRound->rawText;
    }

    return assembled.str();
}

std::string MultiScaleSummarizer::summarizeAction(const FilteredUco& uco) const {
    std::string summary = parsedActionToString(uco.parsedAction);

    if (!uco.rawText.empty()) {
        summary += ": " + uco.rawText;
    }

    // Add context details if available
    if (uco.cabinTemperatureCelsius.has_value()) {
        summary += " (temp=" + std::to_string(static_cast<int>(uco.cabinTemperatureCelsius.value())) + "°C)";
    }

    if (uco.driverMood.has_value() &&
        (uco.driverMood.value() == DriverMood::FRUSTRATED ||
         uco.driverMood.value() == DriverMood::ANGRY)) {
        summary = "[frustrated] " + summary;
    }

    return summary;
}

TokenCount MultiScaleSummarizer::estimateTokenCount(const std::string& text) const {
    // Rough estimation: 1 token ≈ 4 characters for mixed CJK/ASCII
    // CJK characters are roughly 1 token each, ASCII words ~0.25 tokens per char
    TokenCount count = 0;
    for (char ch : text) {
        if (static_cast<unsigned char>(ch) > 127) {
            count++; // CJK character ≈ 1 token
        } else {
            count++; // ASCII char, will be divided later
        }
    }
    return count / 3; // Rough average
}

} // namespace neuromem
