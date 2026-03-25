#pragma once

#include <deque>
#include <string>
#include <unordered_map>

#include "common/config.h"
#include "core/perceptual_cache/uco_validator.h"

namespace neuromem {

// Noise Pruner - suppresses transient sensor jitter
// Implements the pruning rules from architecture design:
// - Temperature: ±3°C within 300s
// - Light level: >40% change in 10s
// - Stress level: >0.5 change in 60s
class NoisePruner {
public:
    explicit NoisePruner(const Config& config);

    // Apply noise pruning to a UCO, returns true if UCO is valid (not noise)
    bool prune(UnifiedContextObject& uco);

    // Reset history (e.g., on trip start)
    void reset();

private:
    struct SensorHistory {
        std::deque<std::pair<Timestamp, float>> samples;
        void addSample(Timestamp ts, float value);
        float getChangeRate(Timestamp now, int32_t windowSeconds) const;
        void trimOlderThan(Timestamp cutoff);
    };

    bool isTemperatureNoise(const UnifiedContextObject& uco);
    bool isLightNoise(const UnifiedContextObject& uco);
    bool isStressNoise(const UnifiedContextObject& uco);

    const Config& config_;
    SensorHistory temperatureHistory_;
    SensorHistory lightHistory_;
    SensorHistory stressHistory_;
    Timestamp lastUcoTimestamp_;
};

} // namespace neuromem
