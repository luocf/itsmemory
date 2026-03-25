#include "engine/engram_lifecycle/dbscan_reorganizer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <numeric>
#include <unordered_map>

#include "common/logger.h"

namespace neuromem {

float ClusterFeature::distanceTo(const ClusterFeature& other) const {
    float dAction = actionType - other.actionType;
    float dTime = timeBin - other.timeBin;
    float dGeo = geoHash - other.geoHash;
    float dPassenger = passengerCount - other.passengerCount;
    return std::sqrt(dAction * dAction + dTime * dTime +
                     dGeo * dGeo + dPassenger * dPassenger);
}

float ClusterFeature::weightedDistanceTo(const ClusterFeature& other,
                                          const FeatureDimensionWeights& weights) const {
    float dAction = (actionType - other.actionType) * weights.actionType;
    float dTime = (timeBin - other.timeBin) * weights.timeBin;
    float dGeo = (geoHash - other.geoHash) * weights.geoHash;
    float dPassenger = (passengerCount - other.passengerCount) * weights.passengerCount;

    // Normalize by total weight to keep distance scale consistent
    float totalWeight = weights.actionType + weights.timeBin +
                        weights.geoHash + weights.passengerCount;
    float normFactor = (totalWeight > 0.01f) ? (1.0f / totalWeight) : 1.0f;

    return std::sqrt((dAction * dAction + dTime * dTime +
                      dGeo * dGeo + dPassenger * dPassenger) * normFactor);
}

DbscanReorganizer::DbscanReorganizer(const Config& config) : config_(config) {}

ClusterFeature DbscanReorganizer::extractFeature(const EventMemoryUnit& emu) const {
    ClusterFeature feature;
    feature.actionType = normalizeActionType(emu.eventType);
    feature.timeBin = normalizeTimeBin(emu.contextSnapshot.timeBin);
    feature.geoHash = normalizeGeoCluster(emu.contextSnapshot.locationCluster);
    feature.passengerCount = normalizePassengerCount(emu.contextSnapshot.passengerCount);
    return feature;
}

ClusteringResult DbscanReorganizer::cluster(const std::vector<EventMemoryUnit>& emus) {
    auto startTime = SteadyClock::now();
    ClusteringResult result;
    result.totalPoints = static_cast<int32_t>(emus.size());

    if (emus.empty()) {
        return result;
    }

    // Extract features
    std::vector<ClusterFeature> features;
    features.reserve(emus.size());
    for (const auto& emu : emus) {
        features.push_back(extractFeature(emu));
    }

    // Compute adaptive eps if dataset is large enough
    float effectiveEps = config_.dbscan.eps;
    if (features.size() >= 10) {
        float adaptiveEps = estimateAdaptiveEps(features);
        // Blend configured eps with adaptive estimate (70% adaptive, 30% configured)
        effectiveEps = 0.7f * adaptiveEps + 0.3f * config_.dbscan.eps;
        // Clamp to reasonable range [0.1, 0.8]
        effectiveEps = std::max(0.1f, std::min(0.8f, effectiveEps));
    }
    result.adaptiveEps = effectiveEps;

    // Pre-compute neighborhoods using weighted distance with adaptive eps
    std::vector<std::vector<size_t>> neighborhoods(features.size());
    for (size_t i = 0; i < features.size(); ++i) {
        neighborhoods[i] = regionQuery(features, i, effectiveEps);
    }

    // DBSCAN labeling: -1 = unvisited, -2 = noise, >=0 = cluster ID
    std::vector<int32_t> labels(features.size(), -1);
    int32_t currentClusterId = 0;

    for (size_t i = 0; i < features.size(); ++i) {
        if (labels[i] != -1) continue;

        const auto& neighbors = neighborhoods[i];
        if (static_cast<int32_t>(neighbors.size()) < config_.dbscan.minSamples) {
            labels[i] = -2;
            continue;
        }

        labels[i] = currentClusterId;
        expandCluster(features, labels, i, currentClusterId, neighborhoods);
        currentClusterId++;

        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            SteadyClock::now() - startTime).count();
        if (elapsed > config_.dbscan.maxExecutionTimeMs) {
            NM_LOG_WARN("DBSCAN execution time limit reached (%lldms), stopping early",
                        static_cast<long long>(elapsed));
            break;
        }
    }

    // Build cluster results with enhanced metrics
    std::unordered_map<int32_t, std::vector<size_t>> clusterMembers;
    for (size_t i = 0; i < labels.size(); ++i) {
        if (labels[i] >= 0) {
            clusterMembers[labels[i]].push_back(i);
        } else if (labels[i] == -2) {
            result.noiseIndices.push_back(i);
        }
    }

    for (auto& [clusterId, members] : clusterMembers) {
        Cluster cluster;
        cluster.clusterId = clusterId;
        cluster.memberIndices = std::move(members);
        cluster.centroid = computeCentroid(features, cluster.memberIndices);
        cluster.density = static_cast<float>(cluster.memberIndices.size());
        cluster.cohesion = computeCohesion(features, cluster.memberIndices, cluster.centroid);

        // Compute average engram strength of cluster members
        float totalStrength = 0.0f;
        for (size_t idx : cluster.memberIndices) {
            totalStrength += emus[idx].engramStrength;
        }
        cluster.avgStrength = totalStrength / static_cast<float>(cluster.memberIndices.size());

        result.clusters.push_back(std::move(cluster));
    }

    result.totalClusters = static_cast<int32_t>(result.clusters.size());
    result.totalNoise = static_cast<int32_t>(result.noiseIndices.size());

    // Compute quality metrics
    result.quality = evaluateQuality(result, features);

    auto endTime = SteadyClock::now();
    result.executionTimeMs = static_cast<float>(
        std::chrono::duration_cast<std::chrono::microseconds>(endTime - startTime).count()) / 1000.0f;

    NM_LOG_INFO("DBSCAN clustering: %d points -> %d clusters + %d noise "
                "(eps=%.3f, silhouette=%.3f, %.2fms)",
                result.totalPoints, result.totalClusters, result.totalNoise,
                result.adaptiveEps, result.quality.silhouetteScore,
                result.executionTimeMs);

    return result;
}

int32_t DbscanReorganizer::assignToExistingCluster(
    const ClusterFeature& feature,
    const ClusteringResult& existingResult,
    const std::vector<ClusterFeature>& allFeatures) {

    float minDist = existingResult.adaptiveEps;
    int32_t bestCluster = -1;

    for (const auto& cluster : existingResult.clusters) {
        float dist = feature.weightedDistanceTo(cluster.centroid, dimensionWeights_);

        // Also consider cluster cohesion: prefer tighter clusters
        float adjustedThreshold = minDist;
        if (cluster.cohesion > 0.01f) {
            // Allow slightly larger distance for loose clusters
            adjustedThreshold = std::min(minDist * 1.5f, minDist + cluster.cohesion * 0.5f);
        }

        if (dist < adjustedThreshold && dist < minDist) {
            minDist = dist;
            bestCluster = cluster.clusterId;
        }
    }

    return bestCluster;
}

ClusterQuality DbscanReorganizer::evaluateQuality(
    const ClusteringResult& result,
    const std::vector<ClusterFeature>& features) const {

    ClusterQuality quality;

    if (result.clusters.empty() || result.clusters.size() < 2) {
        return quality;
    }

    // Build labels array for silhouette computation
    std::vector<int32_t> labels(features.size(), -1);
    for (const auto& cluster : result.clusters) {
        for (size_t idx : cluster.memberIndices) {
            labels[idx] = cluster.clusterId;
        }
    }

    quality.silhouetteScore = computeSilhouetteScore(features, labels, result.totalClusters);

    // Compute average intra-cluster density
    float totalIntra = 0.0f;
    int32_t clusterCount = 0;
    for (const auto& cluster : result.clusters) {
        if (cluster.memberIndices.size() >= 2) {
            totalIntra += cluster.cohesion;
            clusterCount++;
        }
    }
    quality.intraClusterDensity = (clusterCount > 0) ? (totalIntra / clusterCount) : 0.0f;

    // Compute average inter-cluster separation (distance between centroids)
    float totalSeparation = 0.0f;
    int32_t pairCount = 0;
    for (size_t i = 0; i < result.clusters.size(); ++i) {
        for (size_t j = i + 1; j < result.clusters.size(); ++j) {
            totalSeparation += result.clusters[i].centroid.weightedDistanceTo(
                result.clusters[j].centroid, dimensionWeights_);
            pairCount++;
        }
    }
    quality.interClusterSeparation = (pairCount > 0) ? (totalSeparation / pairCount) : 0.0f;

    return quality;
}

void DbscanReorganizer::expandCluster(
    const std::vector<ClusterFeature>& features,
    std::vector<int32_t>& labels,
    size_t pointIdx, int32_t clusterId,
    const std::vector<std::vector<size_t>>& neighborhoods) {

    std::vector<size_t> seedQueue = neighborhoods[pointIdx];
    size_t queueIdx = 0;

    while (queueIdx < seedQueue.size()) {
        size_t neighborIdx = seedQueue[queueIdx++];

        if (labels[neighborIdx] == -2) {
            labels[neighborIdx] = clusterId;
        }

        if (labels[neighborIdx] != -1) {
            continue;
        }

        labels[neighborIdx] = clusterId;

        const auto& neighborNeighbors = neighborhoods[neighborIdx];
        if (static_cast<int32_t>(neighborNeighbors.size()) >= config_.dbscan.minSamples) {
            for (size_t nn : neighborNeighbors) {
                if (labels[nn] == -1 || labels[nn] == -2) {
                    seedQueue.push_back(nn);
                }
            }
        }
    }
}

std::vector<size_t> DbscanReorganizer::regionQuery(
    const std::vector<ClusterFeature>& features, size_t pointIdx, float eps) const {

    std::vector<size_t> neighbors;
    const auto& point = features[pointIdx];

    for (size_t i = 0; i < features.size(); ++i) {
        if (point.weightedDistanceTo(features[i], dimensionWeights_) <= eps) {
            neighbors.push_back(i);
        }
    }

    return neighbors;
}

ClusterFeature DbscanReorganizer::computeCentroid(
    const std::vector<ClusterFeature>& features,
    const std::vector<size_t>& memberIndices) const {

    ClusterFeature centroid;
    if (memberIndices.empty()) return centroid;

    float count = static_cast<float>(memberIndices.size());
    for (size_t idx : memberIndices) {
        centroid.actionType += features[idx].actionType;
        centroid.timeBin += features[idx].timeBin;
        centroid.geoHash += features[idx].geoHash;
        centroid.passengerCount += features[idx].passengerCount;
    }

    centroid.actionType /= count;
    centroid.timeBin /= count;
    centroid.geoHash /= count;
    centroid.passengerCount /= count;

    return centroid;
}

float DbscanReorganizer::computeCohesion(
    const std::vector<ClusterFeature>& features,
    const std::vector<size_t>& memberIndices,
    const ClusterFeature& centroid) const {

    if (memberIndices.size() < 2) return 0.0f;

    float totalDist = 0.0f;
    for (size_t idx : memberIndices) {
        totalDist += features[idx].weightedDistanceTo(centroid, dimensionWeights_);
    }

    return totalDist / static_cast<float>(memberIndices.size());
}

float DbscanReorganizer::estimateAdaptiveEps(
    const std::vector<ClusterFeature>& features) const {

    // K-nearest-neighbor distance method for adaptive eps estimation
    // For each point, compute distance to its k-th nearest neighbor (k = minSamples)
    // The "knee" of the sorted k-distances suggests a good eps value

    int32_t kNeighbors = config_.dbscan.minSamples;
    std::vector<float> kDistances;
    kDistances.reserve(features.size());

    for (size_t i = 0; i < features.size(); ++i) {
        // Compute distances to all other points
        std::vector<float> distances;
        distances.reserve(features.size() - 1);

        for (size_t j = 0; j < features.size(); ++j) {
            if (i == j) continue;
            distances.push_back(
                features[i].weightedDistanceTo(features[j], dimensionWeights_));
        }

        // Find k-th smallest distance
        if (static_cast<int32_t>(distances.size()) >= kNeighbors) {
            std::nth_element(distances.begin(),
                             distances.begin() + kNeighbors - 1,
                             distances.end());
            kDistances.push_back(distances[kNeighbors - 1]);
        }
    }

    if (kDistances.empty()) return config_.dbscan.eps;

    // Sort k-distances and find the "knee" point
    std::sort(kDistances.begin(), kDistances.end());

    // Use the distance at the 75th percentile as the adaptive eps
    // This balances between too many clusters (small eps) and too few (large eps)
    size_t percentile75Idx = static_cast<size_t>(kDistances.size() * 0.75f);
    percentile75Idx = std::min(percentile75Idx, kDistances.size() - 1);

    float adaptiveEps = kDistances[percentile75Idx];

    NM_LOG_DEBUG("Adaptive eps estimation: k=%d, p75=%.4f, median=%.4f",
                 kNeighbors, adaptiveEps,
                 kDistances[kDistances.size() / 2]);

    return adaptiveEps;
}

float DbscanReorganizer::computeSilhouetteScore(
    const std::vector<ClusterFeature>& features,
    const std::vector<int32_t>& labels,
    int32_t numClusters) const {

    if (numClusters < 2) return 0.0f;

    float totalSilhouette = 0.0f;
    int32_t validPoints = 0;

    for (size_t i = 0; i < features.size(); ++i) {
        if (labels[i] < 0) continue; // Skip noise points

        // Compute a(i): average distance to points in same cluster
        float intraSum = 0.0f;
        int32_t intraCount = 0;
        for (size_t j = 0; j < features.size(); ++j) {
            if (i == j || labels[j] != labels[i]) continue;
            intraSum += features[i].weightedDistanceTo(features[j], dimensionWeights_);
            intraCount++;
        }
        float avgIntra = (intraCount > 0) ? (intraSum / intraCount) : 0.0f;

        // Compute b(i): minimum average distance to points in other clusters
        float minInterAvg = std::numeric_limits<float>::max();
        for (int32_t clusterId = 0; clusterId < numClusters; ++clusterId) {
            if (clusterId == labels[i]) continue;

            float interSum = 0.0f;
            int32_t interCount = 0;
            for (size_t j = 0; j < features.size(); ++j) {
                if (labels[j] != clusterId) continue;
                interSum += features[i].weightedDistanceTo(features[j], dimensionWeights_);
                interCount++;
            }

            if (interCount > 0) {
                float avgInter = interSum / interCount;
                minInterAvg = std::min(minInterAvg, avgInter);
            }
        }

        if (minInterAvg == std::numeric_limits<float>::max()) {
            minInterAvg = 0.0f;
        }

        // Silhouette coefficient for point i
        float maxVal = std::max(avgIntra, minInterAvg);
        float silhouette = (maxVal > 0.001f) ? ((minInterAvg - avgIntra) / maxVal) : 0.0f;
        totalSilhouette += silhouette;
        validPoints++;
    }

    return (validPoints > 0) ? (totalSilhouette / validPoints) : 0.0f;
}

float DbscanReorganizer::normalizeActionType(ParsedAction action) const {
    return static_cast<float>(action) / 12.0f;
}

float DbscanReorganizer::normalizeTimeBin(TimeBin timeBin) const {
    return static_cast<float>(timeBin) / 3.0f;
}

float DbscanReorganizer::normalizeGeoCluster(const std::string& geoCluster) const {
    if (geoCluster.empty()) return 0.0f;

    // FNV-1a hash normalized to [0,1]
    uint64_t hash = 14695981039346656037ULL;
    for (char ch : geoCluster) {
        hash ^= static_cast<uint64_t>(ch);
        hash *= 1099511628211ULL;
    }
    return static_cast<float>(hash % 10000) / 10000.0f;
}

float DbscanReorganizer::normalizePassengerCount(int32_t count) const {
    return std::min(1.0f, static_cast<float>(count) / 5.0f);
}

} // namespace neuromem
