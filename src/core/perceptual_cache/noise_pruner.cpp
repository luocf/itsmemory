#include "core/perceptual_cache/noise_pruner.h"

#include <cmath>

#include "common/logger.h"

namespace neuromem {

void NoisePruner::SensorHistory::addSample(Timestamp ts, float value) {
    samples.push_back({ts, value});
    // Keep max 100 samples
    while (samples.size() > 100) {
        samples.pop_front();
    }
}

float NoisePruner::SensorHistory::getChangeRate(Timestamp now, int32_t windowSeconds) const {
    if (samples.size() < 2) return 0.0f;

    auto windowStart = now - std::chrono::seconds(windowSeconds);
    float maxVal = samples.back().second;
    float minVal = samples.back().second;

    for (auto it = samples.rbegin(); it != samples.rend(); ++it) {
        if (it->first < windowStart) break;
        if (it->second > maxVal) maxVal = it->second;
        if (it->second < minVal) minVal = it->second;
    }

    return maxVal - minVal;
}

void NoisePruner::SensorHistory::trimOlderThan(Timestamp cutoff) {
    while (!samples.empty() && samples.front().first < cutoff) {
        samples.pop_front();
    }
}

NoisePruner::NoisePruner(const Config& config) : config_(config) {}

bool NoisePruner::prune(UnifiedContextObject& uco) {
    if (!config_.perceptualCache.noisePrunerEnabled) {
        return true; // Pruning disabled, accept all
    }

    auto now = uco.timestamp;

    // Record sensor values
    temperatureHistory_.addSample(now, uco.cabinTemperatureCelsius);
    lightHistory_.addSample(now, static_cast<float>(uco.lightLevel));
    stressHistory_.addSample(now, uco.stressLevel);

    // Trim old samples (keep last 10 minutes)
    auto cutoff = now - std::chrono::seconds(600);
    temperatureHistory_.trimOlderThan(cutoff);
    lightHistory_.trimOlderThan(cutoff);
    stressHistory_.trimOlderThan(cutoff);

    if (isTemperatureNoise(uco)) {
        NM_LOG_DEBUG("Noise pruned: temperature jitter (±%.1f°C in 300s)",
                     temperatureHistory_.getChangeRate(now, 300));
        // Smooth temperature to previous stable value
        if (temperatureHistory_.samples.size() >= 2) {
            auto prevIt = temperatureHistory_.samples.rbegin();
            ++prevIt;
            uco.cabinTemperatureCelsius = prevIt->second;
        }
    }

    if (isLightNoise(uco)) {
        NM_LOG_DEBUG("Noise pruned: light level jitter");
        if (lightHistory_.samples.size() >= 2) {
            auto prevIt = lightHistory_.samples.rbegin();
            ++prevIt;
            uco.lightLevel = static_cast<LightLevel>(static_cast<int>(prevIt->second));
        }
    }

    if (isStressNoise(uco)) {
        NM_LOG_DEBUG("Noise pruned: stress level jitter (change=%.2f in 60s)",
                     stressHistory_.getChangeRate(now, 60));
        if (stressHistory_.samples.size() >= 2) {
            auto prevIt = stressHistory_.samples.rbegin();
            ++prevIt;
            uco.stressLevel = prevIt->second;
        }
    }

    lastUcoTimestamp_ = now;
    return true; // Always accept UCO, just smooth noisy values
}

void NoisePruner::reset() {
    temperatureHistory_.samples.clear();
    lightHistory_.samples.clear();
    stressHistory_.samples.clear();
}

bool NoisePruner::isTemperatureNoise(const UnifiedContextObject& uco) {
    float changeRate = temperatureHistory_.getChangeRate(uco.timestamp, 300);
    return changeRate > config_.perceptualCache.temperatureThresholdCelsius;
}

bool NoisePruner::isLightNoise(const UnifiedContextObject& uco) {
    if (lightHistory_.samples.size() < 2) return false;
    float changeRate = lightHistory_.getChangeRate(uco.timestamp, 10);
    // Light level is enum 0-3, so >1 change in 10s is suspicious
    return changeRate > 1.0f;
}

bool NoisePruner::isStressNoise(const UnifiedContextObject& uco) {
    float changeRate = stressHistory_.getChangeRate(uco.timestamp, 60);
    return changeRate > config_.perceptualCache.stressChangeThreshold;
}

} // namespace neuromem
