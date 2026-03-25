#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// Per-dimension weight for weighted distance computation
struct FeatureDimensionWeights {
    float actionType = 0.35f;    // Action type is most important for scene identification
    float timeBin = 0.25f;       // Time pattern is second most important
    float geoHash = 0.25f;       // Location cluster
    float passengerCount = 0.15f; // Passenger composition
};

// 4-dimensional feature vector for DBSCAN clustering
struct ClusterFeature {
    float actionType = 0.0f;     // Normalized action category [0,1]
    float timeBin = 0.0f;        // Normalized time bin [0,1]
    float geoHash = 0.0f;        // Normalized geo cluster hash [0,1]
    float passengerCount = 0.0f; // Normalized passenger count [0,1]

    // Unweighted Euclidean distance
    float distanceTo(const ClusterFeature& other) const;

    // Weighted distance using per-dimension weights
    float weightedDistanceTo(const ClusterFeature& other,
                              const FeatureDimensionWeights& weights) const;
};

// Cluster quality metrics
struct ClusterQuality {
    float silhouetteScore = 0.0f;   // [-1, 1], higher is better
    float intraClusterDensity = 0.0f; // Average intra-cluster distance
    float interClusterSeparation = 0.0f; // Average inter-cluster distance
};

// Cluster result
struct Cluster {
    int32_t clusterId = -1;
    std::vector<size_t> memberIndices;
    ClusterFeature centroid;
    float density = 0.0f;
    float cohesion = 0.0f;       // Average distance to centroid (lower = tighter)
    float avgStrength = 0.0f;    // Average engram strength of members
};

// DBSCAN clustering result
struct ClusteringResult {
    std::vector<Cluster> clusters;
    std::vector<size_t> noiseIndices;
    int32_t totalPoints = 0;
    int32_t totalClusters = 0;
    int32_t totalNoise = 0;
    float executionTimeMs = 0.0f;
    float adaptiveEps = 0.3f;    // The eps value actually used
    ClusterQuality quality;
};

// DBSCAN Reorganizer - clusters EMUs into scene patterns
// Enhanced with: weighted dimensions, adaptive eps, density-aware quality metrics
class DbscanReorganizer {
public:
    explicit DbscanReorganizer(const Config& config);

    // Extract 4D feature from an EMU
    ClusterFeature extractFeature(const EventMemoryUnit& emu) const;

    // Run DBSCAN clustering on a set of EMUs
    ClusteringResult cluster(const std::vector<EventMemoryUnit>& emus);

    // Incremental clustering: add new EMU to existing clusters
    int32_t assignToExistingCluster(const ClusterFeature& feature,
                                     const ClusteringResult& existingResult,
                                     const std::vector<ClusterFeature>& allFeatures);

    // Get/set dimension weights
    const FeatureDimensionWeights& getDimensionWeights() const { return dimensionWeights_; }
    void setDimensionWeights(const FeatureDimensionWeights& weights) { dimensionWeights_ = weights; }

    // Compute cluster quality metrics for evaluation
    ClusterQuality evaluateQuality(const ClusteringResult& result,
                                    const std::vector<ClusterFeature>& features) const;

private:
    void expandCluster(const std::vector<ClusterFeature>& features,
                       std::vector<int32_t>& labels,
                       size_t pointIdx, int32_t clusterId,
                       const std::vector<std::vector<size_t>>& neighborhoods);

    std::vector<size_t> regionQuery(const std::vector<ClusterFeature>& features,
                                     size_t pointIdx, float eps) const;

    ClusterFeature computeCentroid(const std::vector<ClusterFeature>& features,
                                    const std::vector<size_t>& memberIndices) const;

    // Compute cluster cohesion (average distance to centroid)
    float computeCohesion(const std::vector<ClusterFeature>& features,
                           const std::vector<size_t>& memberIndices,
                           const ClusterFeature& centroid) const;

    // Adaptive eps estimation based on k-nearest-neighbor distances
    float estimateAdaptiveEps(const std::vector<ClusterFeature>& features) const;

    // Compute silhouette score for quality evaluation
    float computeSilhouetteScore(const std::vector<ClusterFeature>& features,
                                  const std::vector<int32_t>& labels,
                                  int32_t numClusters) const;

    float normalizeActionType(ParsedAction action) const;
    float normalizeTimeBin(TimeBin timeBin) const;
    float normalizeGeoCluster(const std::string& geoCluster) const;
    float normalizePassengerCount(int32_t count) const;

    const Config& config_;
    FeatureDimensionWeights dimensionWeights_;
};

} // namespace neuromem
