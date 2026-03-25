#include "engine/car_retrieval/vector_searcher.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>

#include <faiss/Index.h>
#include <faiss/IndexFlat.h>
#include <faiss/IndexIVFPQ.h>
#include <faiss/index_io.h>

#include "common/error_codes.h"
#include "common/logger.h"
#include "common/timer.h"

namespace neuromem {

// ============================================================
// FAISS IVF-PQ based vector searcher implementation
// ============================================================
// Uses FAISS IndexIVFPQ for approximate nearest neighbor search.
// When real FAISS is linked, provides O(√n) retrieval with PQ
// compression. When FAISS stub is linked (NEUROMEM_FAISS_STUB),
// falls back to brute-force with the same API.
//
// Architecture:
//   - FAISS index stores raw vectors and handles ANN search
//   - Side tables (emuIdToFaissId, faissIdToMeta) map between
//     EMU IDs and FAISS internal IDs, and store per-entry metadata
//     (strength, deleted flag) that FAISS doesn't manage
// ============================================================

struct VectorSearcher::Impl {
    // Per-entry metadata not managed by FAISS
    struct EntryMeta {
        EmuId emuId;
        Strength strength = 0.0f;
        bool deleted = false;
    };

    // FAISS index components
    std::unique_ptr<faiss::IndexFlatL2> quantizer;
    std::unique_ptr<faiss::IndexIVFPQ> index;

    // Mapping: EmuId <-> FAISS internal ID
    std::unordered_map<EmuId, faiss::idx_t> emuIdToFaissId;
    std::unordered_map<faiss::idx_t, EntryMeta> faissIdToMeta;

    // Next available FAISS ID (monotonically increasing)
    faiss::idx_t nextFaissId = 0;

    // Configuration
    std::string indexPath;
    int32_t dimension = 64;

    // IVF-PQ parameters
    // nlist: number of Voronoi cells (inverted lists)
    // pqM: number of PQ sub-quantizers (must divide dimension)
    // pqNbits: bits per sub-quantizer code
    // nprobe: number of cells to visit during search
    static constexpr faiss::idx_t kDefaultNlist = 16;
    static constexpr size_t kDefaultPqM = 8;       // 64 / 8 = 8 bytes per vector
    static constexpr size_t kDefaultPqNbits = 8;
    static constexpr faiss::idx_t kDefaultNprobe = 4;

    // Minimum vectors needed before training IVF-PQ
    // (need at least nlist * 39 training points for good centroids)
    static constexpr int64_t kMinTrainingVectors = 256;

    // Training buffer: accumulates vectors until we have enough to train
    std::vector<float> trainingBuffer;
    std::vector<faiss::idx_t> trainingIds;
    std::vector<EntryMeta> trainingMeta;
    bool indexTrained = false;

    void createFreshIndex() {
        quantizer = std::make_unique<faiss::IndexFlatL2>(dimension);
        index = std::make_unique<faiss::IndexIVFPQ>(
            quantizer.get(), dimension, kDefaultNlist, kDefaultPqM, kDefaultPqNbits);
        index->nprobe = kDefaultNprobe;
        indexTrained = false;
    }

    // Train the index and flush the training buffer into it
    void trainAndFlush() {
        if (trainingBuffer.empty()) return;

        int64_t numVectors = static_cast<int64_t>(trainingBuffer.size()) / dimension;
        NM_LOG_INFO("Training FAISS IVF-PQ index with %lld vectors...",
                    static_cast<long long>(numVectors));

        index->train(numVectors, trainingBuffer.data());
        indexTrained = true;

        // Add all buffered vectors to the trained index
        index->add_with_ids(numVectors, trainingBuffer.data(), trainingIds.data());

        // Register metadata
        for (size_t i = 0; i < trainingMeta.size(); ++i) {
            faissIdToMeta[trainingIds[i]] = std::move(trainingMeta[i]);
        }

        // Clear training buffer
        trainingBuffer.clear();
        trainingBuffer.shrink_to_fit();
        trainingIds.clear();
        trainingIds.shrink_to_fit();
        trainingMeta.clear();
        trainingMeta.shrink_to_fit();

        NM_LOG_INFO("FAISS index trained and populated: ntotal=%lld",
                    static_cast<long long>(index->ntotal));
    }

    // Convert squared L2 distance to cosine similarity approximation
    // Assumes vectors are roughly unit-normalized
    static float distanceToSimilarity(float squaredL2Distance) {
        // For unit vectors: ||a-b||^2 = 2 - 2*cos(a,b)
        // => cos(a,b) = 1 - ||a-b||^2 / 2
        float similarity = 1.0f - squaredL2Distance / 2.0f;
        return std::max(0.0f, std::min(1.0f, similarity));
    }
};

VectorSearcher::VectorSearcher(const Config& config)
    : impl_(std::make_unique<Impl>()), config_(config) {
    impl_->createFreshIndex();
}

VectorSearcher::~VectorSearcher() = default;

ErrorCode VectorSearcher::initialize(const std::string& indexPath) {
    impl_->indexPath = indexPath;

    auto loadResult = load(indexPath);
    if (loadResult != ErrorCode::OK) {
        NM_LOG_INFO("No existing FAISS index found at %s, starting fresh", indexPath.c_str());
        impl_->createFreshIndex();
    }

    NM_LOG_INFO("Vector searcher initialized: dim=%d, nlist=%lld, pqM=%zu, nprobe=%lld",
                impl_->dimension,
                static_cast<long long>(Impl::kDefaultNlist),
                Impl::kDefaultPqM,
                static_cast<long long>(Impl::kDefaultNprobe));
    return ErrorCode::OK;
}

ErrorCode VectorSearcher::addEmbedding(const EmuId& emuId,
                                        const std::vector<float>& embedding,
                                        Strength strength) {
    if (static_cast<int32_t>(embedding.size()) != impl_->dimension) {
        NM_LOG_ERROR("Embedding dimension mismatch: expected %d, got %zu",
                     impl_->dimension, embedding.size());
        return ErrorCode::INVALID_UCO;
    }

    // If already exists, mark old entry as deleted and add new one
    auto existingIt = impl_->emuIdToFaissId.find(emuId);
    if (existingIt != impl_->emuIdToFaissId.end()) {
        // Mark old FAISS entry as logically deleted
        auto metaIt = impl_->faissIdToMeta.find(existingIt->second);
        if (metaIt != impl_->faissIdToMeta.end()) {
            metaIt->second.deleted = true;
        }
    }

    // Assign a new FAISS ID
    faiss::idx_t faissId = impl_->nextFaissId++;

    Impl::EntryMeta meta;
    meta.emuId = emuId;
    meta.strength = strength;
    meta.deleted = false;

    if (!impl_->indexTrained) {
        // Buffer vectors until we have enough to train
        impl_->trainingBuffer.insert(impl_->trainingBuffer.end(),
                                     embedding.begin(), embedding.end());
        impl_->trainingIds.push_back(faissId);
        impl_->trainingMeta.push_back(meta);
        impl_->emuIdToFaissId[emuId] = faissId;

        int64_t bufferedCount = static_cast<int64_t>(impl_->trainingIds.size());
        if (bufferedCount >= Impl::kMinTrainingVectors) {
            impl_->trainAndFlush();
        }
    } else {
        // Index is trained, add directly
        impl_->index->add_with_ids(1, embedding.data(), &faissId);
        impl_->faissIdToMeta[faissId] = meta;
        impl_->emuIdToFaissId[emuId] = faissId;
    }

    return ErrorCode::OK;
}

ErrorCode VectorSearcher::removeEmbedding(const EmuId& emuId) {
    auto it = impl_->emuIdToFaissId.find(emuId);
    if (it == impl_->emuIdToFaissId.end()) {
        return ErrorCode::EMU_NOT_FOUND;
    }

    // Logical delete: mark in metadata, physical removal on compact()
    auto metaIt = impl_->faissIdToMeta.find(it->second);
    if (metaIt != impl_->faissIdToMeta.end()) {
        metaIt->second.deleted = true;
    }

    // Also check training buffer
    for (auto& bufMeta : impl_->trainingMeta) {
        if (bufMeta.emuId == emuId) {
            bufMeta.deleted = true;
        }
    }

    return ErrorCode::OK;
}

std::vector<VectorMatch> VectorSearcher::search(const std::vector<float>& queryEmbedding,
                                                  int32_t maxResults) const {
    ScopedTimer timer("VectorSearcher::search");
    std::vector<VectorMatch> results;

    if (static_cast<int32_t>(queryEmbedding.size()) != impl_->dimension) {
        NM_LOG_ERROR("Query embedding dimension mismatch");
        return results;
    }

    // Search in the trained FAISS index
    if (impl_->indexTrained && impl_->index->ntotal > 0) {
        // Request more results than needed to account for deleted entries
        int32_t searchK = std::min(static_cast<int32_t>(impl_->index->ntotal),
                                   maxResults * 3);

        std::vector<float> distances(searchK);
        std::vector<faiss::idx_t> labels(searchK);

        impl_->index->search(1, queryEmbedding.data(), searchK,
                             distances.data(), labels.data());

        for (int32_t i = 0; i < searchK && static_cast<int32_t>(results.size()) < maxResults; ++i) {
            if (labels[i] < 0) continue; // invalid result

            auto metaIt = impl_->faissIdToMeta.find(labels[i]);
            if (metaIt == impl_->faissIdToMeta.end()) continue;
            if (metaIt->second.deleted) continue;

            VectorMatch match;
            match.emuId = metaIt->second.emuId;
            match.score = Impl::distanceToSimilarity(distances[i]);
            match.distance = std::sqrt(std::max(0.0f, distances[i]));
            match.engramStrength = metaIt->second.strength;
            results.push_back(match);
        }
    }

    // Also search in the training buffer (not yet indexed)
    if (!impl_->trainingMeta.empty()) {
        struct BufferMatch {
            float distance;
            size_t index;
        };
        std::vector<BufferMatch> bufferMatches;

        int64_t numBuffered = static_cast<int64_t>(impl_->trainingMeta.size());
        for (int64_t i = 0; i < numBuffered; ++i) {
            if (impl_->trainingMeta[i].deleted) continue;

            const float* vec = impl_->trainingBuffer.data() + i * impl_->dimension;
            float squaredDist = 0.0f;
            for (int32_t d = 0; d < impl_->dimension; ++d) {
                float diff = queryEmbedding[d] - vec[d];
                squaredDist += diff * diff;
            }
            bufferMatches.push_back({squaredDist, static_cast<size_t>(i)});
        }

        std::sort(bufferMatches.begin(), bufferMatches.end(),
                  [](const BufferMatch& a, const BufferMatch& b) {
                      return a.distance < b.distance;
                  });

        for (const auto& bm : bufferMatches) {
            if (static_cast<int32_t>(results.size()) >= maxResults) break;

            const auto& meta = impl_->trainingMeta[bm.index];
            VectorMatch match;
            match.emuId = meta.emuId;
            match.score = Impl::distanceToSimilarity(bm.distance);
            match.distance = std::sqrt(std::max(0.0f, bm.distance));
            match.engramStrength = meta.strength;
            results.push_back(match);
        }
    }

    // Sort combined results by score descending
    std::sort(results.begin(), results.end(),
              [](const VectorMatch& a, const VectorMatch& b) {
                  return a.score > b.score;
              });

    if (static_cast<int32_t>(results.size()) > maxResults) {
        results.resize(maxResults);
    }

    NM_LOG_DEBUG("Vector search: found=%zu (index=%lld, buffer=%zu)",
                 results.size(),
                 static_cast<long long>(impl_->index->ntotal),
                 impl_->trainingMeta.size());

    return results;
}

ErrorCode VectorSearcher::updateStrength(const EmuId& emuId, Strength newStrength) {
    auto it = impl_->emuIdToFaissId.find(emuId);
    if (it == impl_->emuIdToFaissId.end()) {
        return ErrorCode::EMU_NOT_FOUND;
    }

    auto metaIt = impl_->faissIdToMeta.find(it->second);
    if (metaIt != impl_->faissIdToMeta.end()) {
        metaIt->second.strength = newStrength;
        return ErrorCode::OK;
    }

    // Check training buffer
    for (auto& bufMeta : impl_->trainingMeta) {
        if (bufMeta.emuId == emuId) {
            bufMeta.strength = newStrength;
            return ErrorCode::OK;
        }
    }

    return ErrorCode::EMU_NOT_FOUND;
}

int64_t VectorSearcher::size() const {
    int64_t count = 0;

    // Count non-deleted entries in FAISS index
    for (const auto& [faissId, meta] : impl_->faissIdToMeta) {
        if (!meta.deleted) count++;
    }

    // Count non-deleted entries in training buffer
    for (const auto& meta : impl_->trainingMeta) {
        if (!meta.deleted) count++;
    }

    return count;
}

ErrorCode VectorSearcher::save(const std::string& path) const {
    // Flush training buffer before saving if possible
    // (const method, so we save what we have)

    // Save FAISS index
    std::string faissPath = path + ".faiss";
    if (impl_->indexTrained && impl_->index->ntotal > 0) {
        faiss::write_index(impl_->index.get(), faissPath.c_str());
    }

    // Save metadata side table (FAISS doesn't store EmuId or strength)
    std::string metaPath = path + ".meta";
    FILE* metaFile = std::fopen(metaPath.c_str(), "wb");
    if (!metaFile) {
        NM_LOG_ERROR("Failed to save vector metadata to %s", metaPath.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    // Header: [magic][version][dimension][nextFaissId][indexTrained][numMeta][numBuffer]
    const char magic[4] = {'N', 'M', 'V', 'S'}; // NeuroMem Vector Searcher
    uint32_t version = 2; // v2 = FAISS-based format
    std::fwrite(magic, 1, 4, metaFile);
    std::fwrite(&version, sizeof(version), 1, metaFile);
    std::fwrite(&impl_->dimension, sizeof(impl_->dimension), 1, metaFile);
    std::fwrite(&impl_->nextFaissId, sizeof(impl_->nextFaissId), 1, metaFile);
    uint8_t trainedFlag = impl_->indexTrained ? 1 : 0;
    std::fwrite(&trainedFlag, sizeof(trainedFlag), 1, metaFile);

    // Write indexed metadata
    int64_t numMeta = static_cast<int64_t>(impl_->faissIdToMeta.size());
    std::fwrite(&numMeta, sizeof(numMeta), 1, metaFile);

    for (const auto& [faissId, meta] : impl_->faissIdToMeta) {
        std::fwrite(&faissId, sizeof(faissId), 1, metaFile);
        int32_t idLen = static_cast<int32_t>(meta.emuId.size());
        std::fwrite(&idLen, sizeof(idLen), 1, metaFile);
        std::fwrite(meta.emuId.data(), 1, idLen, metaFile);
        std::fwrite(&meta.strength, sizeof(meta.strength), 1, metaFile);
        uint8_t deletedFlag = meta.deleted ? 1 : 0;
        std::fwrite(&deletedFlag, sizeof(deletedFlag), 1, metaFile);
    }

    // Write training buffer
    int64_t numBuffer = static_cast<int64_t>(impl_->trainingMeta.size());
    std::fwrite(&numBuffer, sizeof(numBuffer), 1, metaFile);

    for (int64_t i = 0; i < numBuffer; ++i) {
        const auto& meta = impl_->trainingMeta[i];
        faiss::idx_t fid = impl_->trainingIds[i];
        std::fwrite(&fid, sizeof(fid), 1, metaFile);
        int32_t idLen = static_cast<int32_t>(meta.emuId.size());
        std::fwrite(&idLen, sizeof(idLen), 1, metaFile);
        std::fwrite(meta.emuId.data(), 1, idLen, metaFile);
        std::fwrite(&meta.strength, sizeof(meta.strength), 1, metaFile);
        uint8_t deletedFlag = meta.deleted ? 1 : 0;
        std::fwrite(&deletedFlag, sizeof(deletedFlag), 1, metaFile);

        // Write the embedding vector from training buffer
        const float* vec = impl_->trainingBuffer.data() + i * impl_->dimension;
        std::fwrite(vec, sizeof(float), impl_->dimension, metaFile);
    }

    std::fclose(metaFile);

    int64_t totalEntries = size();
    NM_LOG_INFO("Vector index saved: %lld entries (index=%lld, buffer=%lld) to %s",
                static_cast<long long>(totalEntries),
                static_cast<long long>(impl_->index->ntotal),
                static_cast<long long>(numBuffer),
                path.c_str());
    return ErrorCode::OK;
}

ErrorCode VectorSearcher::load(const std::string& path) {
    std::string metaPath = path + ".meta";
    FILE* metaFile = std::fopen(metaPath.c_str(), "rb");
    if (!metaFile) {
        return ErrorCode::STORAGE_ERROR;
    }

    // Read and verify header
    char magic[4];
    if (std::fread(magic, 1, 4, metaFile) != 4 ||
        magic[0] != 'N' || magic[1] != 'M' || magic[2] != 'V' || magic[3] != 'S') {
        std::fclose(metaFile);
        return ErrorCode::INDEX_CORRUPTED;
    }

    uint32_t version;
    if (std::fread(&version, sizeof(version), 1, metaFile) != 1 || version != 2) {
        std::fclose(metaFile);
        NM_LOG_WARN("Incompatible vector index version: %u (expected 2)", version);
        return ErrorCode::INDEX_CORRUPTED;
    }

    int32_t dimension;
    std::fread(&dimension, sizeof(dimension), 1, metaFile);
    if (dimension != impl_->dimension) {
        std::fclose(metaFile);
        NM_LOG_ERROR("Vector index dimension mismatch: expected %d, got %d",
                     impl_->dimension, dimension);
        return ErrorCode::INDEX_CORRUPTED;
    }

    faiss::idx_t nextId;
    std::fread(&nextId, sizeof(nextId), 1, metaFile);

    uint8_t trainedFlag;
    std::fread(&trainedFlag, sizeof(trainedFlag), 1, metaFile);
    bool wasTrained = (trainedFlag != 0);

    // Load FAISS index if it was trained
    std::string faissPath = path + ".faiss";
    if (wasTrained) {
        faiss::Index* rawIndex = faiss::read_index(faissPath.c_str());
        if (!rawIndex) {
            std::fclose(metaFile);
            NM_LOG_ERROR("Failed to load FAISS index from %s", faissPath.c_str());
            return ErrorCode::INDEX_CORRUPTED;
        }

        auto* ivfpqIndex = dynamic_cast<faiss::IndexIVFPQ*>(rawIndex);
        if (!ivfpqIndex) {
            delete rawIndex;
            std::fclose(metaFile);
            NM_LOG_ERROR("Loaded FAISS index is not IndexIVFPQ");
            return ErrorCode::INDEX_CORRUPTED;
        }

        // Take ownership — the quantizer is owned by the IVF index in
        // the stub implementation, so we create a new one
        impl_->quantizer = std::make_unique<faiss::IndexFlatL2>(dimension);
        impl_->index.reset(ivfpqIndex);
        impl_->index->nprobe = Impl::kDefaultNprobe;
        impl_->indexTrained = true;
    } else {
        impl_->createFreshIndex();
    }

    // Load indexed metadata
    int64_t numMeta;
    std::fread(&numMeta, sizeof(numMeta), 1, metaFile);

    impl_->emuIdToFaissId.clear();
    impl_->faissIdToMeta.clear();

    for (int64_t i = 0; i < numMeta; ++i) {
        faiss::idx_t faissId;
        std::fread(&faissId, sizeof(faissId), 1, metaFile);

        Impl::EntryMeta meta;
        int32_t idLen;
        std::fread(&idLen, sizeof(idLen), 1, metaFile);
        meta.emuId.resize(idLen);
        std::fread(&meta.emuId[0], 1, idLen, metaFile);
        std::fread(&meta.strength, sizeof(meta.strength), 1, metaFile);
        uint8_t deletedFlag;
        std::fread(&deletedFlag, sizeof(deletedFlag), 1, metaFile);
        meta.deleted = (deletedFlag != 0);

        if (!meta.deleted) {
            impl_->emuIdToFaissId[meta.emuId] = faissId;
        }
        impl_->faissIdToMeta[faissId] = std::move(meta);
    }

    // Load training buffer
    int64_t numBuffer;
    std::fread(&numBuffer, sizeof(numBuffer), 1, metaFile);

    impl_->trainingBuffer.clear();
    impl_->trainingIds.clear();
    impl_->trainingMeta.clear();

    if (numBuffer > 0) {
        impl_->trainingBuffer.resize(numBuffer * dimension);
        impl_->trainingIds.resize(numBuffer);
        impl_->trainingMeta.resize(numBuffer);

        for (int64_t i = 0; i < numBuffer; ++i) {
            faiss::idx_t fid;
            std::fread(&fid, sizeof(fid), 1, metaFile);
            impl_->trainingIds[i] = fid;

            Impl::EntryMeta meta;
            int32_t idLen;
            std::fread(&idLen, sizeof(idLen), 1, metaFile);
            meta.emuId.resize(idLen);
            std::fread(&meta.emuId[0], 1, idLen, metaFile);
            std::fread(&meta.strength, sizeof(meta.strength), 1, metaFile);
            uint8_t deletedFlag;
            std::fread(&deletedFlag, sizeof(deletedFlag), 1, metaFile);
            meta.deleted = (deletedFlag != 0);

            if (!meta.deleted) {
                impl_->emuIdToFaissId[meta.emuId] = fid;
            }
            impl_->trainingMeta[i] = std::move(meta);

            // Read embedding vector
            float* vec = impl_->trainingBuffer.data() + i * dimension;
            std::fread(vec, sizeof(float), dimension, metaFile);
        }
    }

    impl_->nextFaissId = nextId;
    std::fclose(metaFile);

    NM_LOG_INFO("Vector index loaded: %lld entries (index=%lld, buffer=%lld) from %s",
                static_cast<long long>(size()),
                static_cast<long long>(impl_->index->ntotal),
                static_cast<long long>(numBuffer),
                path.c_str());
    return ErrorCode::OK;
}

ErrorCode VectorSearcher::rebuild(
    const std::vector<std::pair<EmuId, std::vector<float>>>& embeddings) {
    clear();

    for (const auto& [emuId, embedding] : embeddings) {
        addEmbedding(emuId, embedding, 0.5f);
    }

    // Force training if we have enough vectors
    if (!impl_->indexTrained &&
        static_cast<int64_t>(impl_->trainingIds.size()) >= Impl::kMinTrainingVectors) {
        impl_->trainAndFlush();
    }

    NM_LOG_INFO("Vector index rebuilt: %lld entries", static_cast<long long>(size()));
    return ErrorCode::OK;
}

void VectorSearcher::compact() {
    // Collect all non-deleted entries with their embeddings
    std::vector<std::pair<EmuId, std::vector<float>>> activeEntries;
    std::unordered_map<EmuId, Strength> strengthMap;

    // From FAISS index
    if (impl_->indexTrained && impl_->index->ntotal > 0) {
        for (const auto& [faissId, meta] : impl_->faissIdToMeta) {
            if (meta.deleted) continue;

            // Reconstruct vector from FAISS index
            std::vector<float> vec(impl_->dimension);
            try {
                impl_->index->reconstruct(faissId, vec.data());
            } catch (...) {
                // If reconstruction fails (e.g. IVF-PQ lossy), skip this entry
                continue;
            }

            activeEntries.push_back({meta.emuId, std::move(vec)});
            strengthMap[meta.emuId] = meta.strength;
        }
    }

    // From training buffer
    for (size_t i = 0; i < impl_->trainingMeta.size(); ++i) {
        const auto& meta = impl_->trainingMeta[i];
        if (meta.deleted) continue;

        std::vector<float> vec(impl_->dimension);
        const float* src = impl_->trainingBuffer.data() + i * impl_->dimension;
        std::copy(src, src + impl_->dimension, vec.begin());

        activeEntries.push_back({meta.emuId, std::move(vec)});
        strengthMap[meta.emuId] = meta.strength;
    }

    // Rebuild from scratch
    clear();
    for (const auto& [emuId, embedding] : activeEntries) {
        Strength strength = 0.5f;
        auto sIt = strengthMap.find(emuId);
        if (sIt != strengthMap.end()) {
            strength = sIt->second;
        }
        addEmbedding(emuId, embedding, strength);
    }

    // Force training if we have enough
    if (!impl_->indexTrained &&
        static_cast<int64_t>(impl_->trainingIds.size()) >= Impl::kMinTrainingVectors) {
        impl_->trainAndFlush();
    }

    NM_LOG_DEBUG("Vector index compacted: %lld active entries",
                 static_cast<long long>(size()));
}

void VectorSearcher::clear() {
    impl_->createFreshIndex();
    impl_->emuIdToFaissId.clear();
    decltype(impl_->emuIdToFaissId)().swap(impl_->emuIdToFaissId);
    impl_->faissIdToMeta.clear();
    decltype(impl_->faissIdToMeta)().swap(impl_->faissIdToMeta);
    impl_->trainingBuffer.clear();
    impl_->trainingBuffer.shrink_to_fit();
    impl_->trainingIds.clear();
    impl_->trainingIds.shrink_to_fit();
    impl_->trainingMeta.clear();
    impl_->trainingMeta.shrink_to_fit();
    impl_->nextFaissId = 0;
}

} // namespace neuromem
