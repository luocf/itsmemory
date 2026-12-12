#include "security/trip_flusher.h"

#include <algorithm>

#include "common/logger.h"
#include "common/timer.h"

namespace neuromem {

TripFlusher::TripFlusher(const Config& config) : config_(config) {}

TripFlusher::~TripFlusher() = default;

void TripFlusher::setFlushCallback(FlushCallback callback) {
    flushCallback_ = std::move(callback);
}

ErrorCode TripFlusher::onTripStart(const TripChainId& tripId) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (tripState_.load() == TripState::ACTIVE) {
        NM_LOG_WARN("Trip already active: %s, starting new trip: %s",
                    currentTripId_.c_str(), tripId.c_str());
    }

    currentTripId_ = tripId;
    tripState_.store(TripState::ACTIVE);
    tripStartTime_ = std::chrono::system_clock::now();
    pendingEmus_.clear();

    const bool robot = config_.domain.name == "robot";
    NM_LOG_INFO("%s started: %s", robot ? "Session" : "Trip", tripId.c_str());
    NM_AUDIT(robot ? "SESSION_START" : "TRIP_START",
             std::string(robot ? "session_id=" : "trip_id=") + tripId);

    return ErrorCode::OK;
}

TripFlushResult TripFlusher::onTripEnd(const TripChainId& tripId) {
    ScopedTimer timer("TripFlusher::onTripEnd");
    TripFlushResult result;

    std::lock_guard<std::mutex> lock(mutex_);

    if (tripState_.load() != TripState::ACTIVE) {
        result.errorMessage = "No active trip to end";
        NM_LOG_WARN("Trip end called but no active trip");
        return result;
    }

    if (currentTripId_ != tripId) {
        result.errorMessage = "Trip ID mismatch: expected " + currentTripId_ +
                              ", got " + tripId;
        NM_LOG_WARN("%s", result.errorMessage.c_str());
        return result;
    }

    tripState_.store(TripState::FLUSHING);

    // Check minimum trip duration
    auto tripDuration = std::chrono::duration_cast<std::chrono::minutes>(
        std::chrono::system_clock::now() - tripStartTime_).count();

    if (tripDuration < config_.tripFlush.minTripDurationMinutes) {
        NM_LOG_INFO("Trip too short (%lld min < %d min), skipping flush",
                    static_cast<long long>(tripDuration),
                    config_.tripFlush.minTripDurationMinutes);
        tripState_.store(TripState::IDLE);
        result.success = true;
        return result;
    }

    // Filter EMUs by strength threshold
    std::vector<EventMemoryUnit> toFlush;
    for (const auto& emu : pendingEmus_) {
        if (shouldFlushEmu(emu)) {
            toFlush.push_back(emu);
            result.emusFlushed++;
        } else {
            result.emusSkipped++;
        }
    }

    // Execute flush
    if (!toFlush.empty() && flushCallback_) {
        auto startTime = SteadyClock::now();
        auto err = flushCallback_(toFlush);
        auto endTime = SteadyClock::now();

        result.executionTimeMs = static_cast<float>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                endTime - startTime).count()) / 1000.0f;

        if (err != ErrorCode::OK) {
            result.success = false;
            result.errorMessage = "Flush failed: " + errorCodeToString(err);
            NM_LOG_ERROR("Trip flush failed: %s", result.errorMessage.c_str());
        } else {
            result.success = true;
        }

        // Check timeout (200ms)
        if (result.executionTimeMs > static_cast<float>(config_.tripFlush.flushTimeoutMs)) {
            NM_LOG_WARN("Trip flush exceeded timeout: %.1fms > %dms",
                        result.executionTimeMs, config_.tripFlush.flushTimeoutMs);
        }
    } else {
        result.success = true;
    }

    NM_LOG_INFO("Trip ended: %s, flushed=%d, skipped=%d, time=%.1fms",
                tripId.c_str(), result.emusFlushed, result.emusSkipped,
                result.executionTimeMs);

    NM_AUDIT((config_.domain.name == "robot") ? "SESSION_END" : "TRIP_END",
             std::string(config_.domain.name == "robot" ? "session_id=" : "trip_id=") + tripId +
             " flushed=" + std::to_string(result.emusFlushed) +
             " time_ms=" + std::to_string(static_cast<int>(result.executionTimeMs)));

    pendingEmus_.clear();
    tripState_.store(TripState::IDLE);

    return result;
}

void TripFlusher::addPendingEmu(const EventMemoryUnit& emu) {
    std::lock_guard<std::mutex> lock(mutex_);
    pendingEmus_.push_back(emu);
}

TripState TripFlusher::getTripState() const {
    return tripState_.load();
}

TripChainId TripFlusher::getCurrentTripId() const {
    return currentTripId_;
}

int32_t TripFlusher::getPendingCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<int32_t>(pendingEmus_.size());
}

TripFlushResult TripFlusher::forceFlush() {
    TripFlushResult result;
    std::lock_guard<std::mutex> lock(mutex_);

    if (pendingEmus_.empty()) {
        result.success = true;
        return result;
    }

    if (flushCallback_) {
        auto err = flushCallback_(pendingEmus_);
        result.emusFlushed = static_cast<int32_t>(pendingEmus_.size());
        result.success = (err == ErrorCode::OK);
        if (!result.success) {
            result.errorMessage = errorCodeToString(err);
        }
        pendingEmus_.clear();
    }

    return result;
}

bool TripFlusher::shouldFlushEmu(const EventMemoryUnit& emu) const {
    // Only flush EMUs with sufficient strength
    if (emu.engramStrength < config_.tripFlush.minStrengthForFlush) {
        return false;
    }

    // Don't flush already forgotten EMUs
    if (emu.state == MemoryState::FORGOTTEN) {
        return false;
    }

    return true;
}

} // namespace neuromem
