#include "faiss/Index.h"
#include "faiss/IndexFlat.h"
#include "faiss/IndexIVFPQ.h"
#include "faiss/index_io.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <vector>
#include <limits>

namespace faiss {

// ============================================================
// Helper: compute L2 distance between two vectors
// ============================================================
static float computeL2Distance(const float* a, const float* b, idx_t dim) {
    float sum = 0.0f;
    for (idx_t i = 0; i < dim; ++i) {
        float diff = a[i] - b[i];
        sum += diff * diff;
    }
    return sum; // squared L2 distance (FAISS convention)
}

// ============================================================
// Helper: compute inner product between two vectors
// ============================================================
static float computeInnerProduct(const float* a, const float* b, idx_t dim) {
    float sum = 0.0f;
    for (idx_t i = 0; i < dim; ++i) {
        sum += a[i] * b[i];
    }
    return sum;
}

// ============================================================
// IndexFlatL2::search — brute-force L2 search
// ============================================================
void IndexFlatL2::search(idx_t n, const float* x, idx_t k,
                         float* distances, idx_t* labels) const {
    for (idx_t qi = 0; qi < n; ++qi) {
        const float* query = x + qi * d;

        // Collect all distances
        struct DistLabel {
            float dist;
            idx_t label;
        };
        std::vector<DistLabel> candidates(ntotal);

        for (idx_t i = 0; i < ntotal; ++i) {
            candidates[i].dist = computeL2Distance(query, xb.data() + i * d, d);
            candidates[i].label = i;
        }

        // Partial sort to find top-k smallest distances
        idx_t resultCount = std::min(k, static_cast<idx_t>(candidates.size()));
        std::partial_sort(candidates.begin(),
                          candidates.begin() + resultCount,
                          candidates.end(),
                          [](const DistLabel& a, const DistLabel& b) {
                              return a.dist < b.dist;
                          });

        // Fill output
        for (idx_t i = 0; i < k; ++i) {
            if (i < resultCount) {
                distances[qi * k + i] = candidates[i].dist;
                labels[qi * k + i] = candidates[i].label;
            } else {
                distances[qi * k + i] = std::numeric_limits<float>::max();
                labels[qi * k + i] = -1;
            }
        }
    }
}

// ============================================================
// IndexFlatIP::search — brute-force inner product search
// ============================================================
void IndexFlatIP::search(idx_t n, const float* x, idx_t k,
                         float* distances, idx_t* labels) const {
    for (idx_t qi = 0; qi < n; ++qi) {
        const float* query = x + qi * d;

        struct DistLabel {
            float dist;
            idx_t label;
        };
        std::vector<DistLabel> candidates(ntotal);

        for (idx_t i = 0; i < ntotal; ++i) {
            candidates[i].dist = computeInnerProduct(query, xb.data() + i * d, d);
            candidates[i].label = i;
        }

        idx_t resultCount = std::min(k, static_cast<idx_t>(candidates.size()));
        // Inner product: larger is better
        std::partial_sort(candidates.begin(),
                          candidates.begin() + resultCount,
                          candidates.end(),
                          [](const DistLabel& a, const DistLabel& b) {
                              return a.dist > b.dist;
                          });

        for (idx_t i = 0; i < k; ++i) {
            if (i < resultCount) {
                distances[qi * k + i] = candidates[i].dist;
                labels[qi * k + i] = candidates[i].label;
            } else {
                distances[qi * k + i] = -std::numeric_limits<float>::max();
                labels[qi * k + i] = -1;
            }
        }
    }
}

// ============================================================
// IndexIVFPQ::search — brute-force fallback (ignores IVF/PQ)
// ============================================================
void IndexIVFPQ::search(idx_t n, const float* x, idx_t k,
                        float* distances, idx_t* labels) const {
    for (idx_t qi = 0; qi < n; ++qi) {
        const float* query = x + qi * d;

        struct DistLabel {
            float dist;
            idx_t label;
        };
        std::vector<DistLabel> candidates;
        candidates.reserve(ntotal);

        for (idx_t i = 0; i < ntotal; ++i) {
            float dist = computeL2Distance(query, xb.data() + i * d, d);
            candidates.push_back({dist, ids[i]});
        }

        idx_t resultCount = std::min(k, static_cast<idx_t>(candidates.size()));
        std::partial_sort(candidates.begin(),
                          candidates.begin() + resultCount,
                          candidates.end(),
                          [](const DistLabel& a, const DistLabel& b) {
                              return a.dist < b.dist;
                          });

        for (idx_t i = 0; i < k; ++i) {
            if (i < resultCount) {
                distances[qi * k + i] = candidates[i].dist;
                labels[qi * k + i] = candidates[i].label;
            } else {
                distances[qi * k + i] = std::numeric_limits<float>::max();
                labels[qi * k + i] = -1;
            }
        }
    }
}

// ============================================================
// IndexIVFPQ::remove_ids
// ============================================================
size_t IndexIVFPQ::remove_ids(const std::vector<idx_t>& idsToRemove) {
    size_t removed = 0;
    for (size_t i = 0; i < ids.size(); ) {
        bool shouldRemove = false;
        for (const auto& rid : idsToRemove) {
            if (ids[i] == rid) {
                shouldRemove = true;
                break;
            }
        }
        if (shouldRemove) {
            // Swap with last element and pop
            size_t lastIdx = ids.size() - 1;
            if (i != lastIdx) {
                ids[i] = ids[lastIdx];
                std::memcpy(xb.data() + i * d,
                            xb.data() + lastIdx * d,
                            d * sizeof(float));
            }
            ids.pop_back();
            xb.resize(xb.size() - d);
            ntotal--;
            removed++;
        } else {
            ++i;
        }
    }
    return removed;
}

// ============================================================
// Index I/O — Binary file format
// ============================================================
// File format (stub):
//   Magic:     "FAIS" (4 bytes)
//   Version:   uint32_t = 1
//   IndexType: uint32_t (0=FlatL2, 1=FlatIP, 2=IVFPQ)
//   Dimension: int64_t
//   NumTotal:  int64_t
//   [type-specific data]
//   Vectors:   float[ntotal * d]
//   IDs:       int64_t[ntotal] (IVFPQ only)
// ============================================================

static const char FAISS_STUB_MAGIC[4] = {'F', 'A', 'I', 'S'};
static const uint32_t FAISS_STUB_VERSION = 1;

enum StubIndexType : uint32_t {
    STUB_FLAT_L2 = 0,
    STUB_FLAT_IP = 1,
    STUB_IVFPQ = 2
};

void write_index(const Index* idx, const char* fname) {
    FILE* f = std::fopen(fname, "wb");
    if (!f) return;
    write_index(idx, f);
    std::fclose(f);
}

void write_index(const Index* idx, FILE* f) {
    // Magic + version
    std::fwrite(FAISS_STUB_MAGIC, 1, 4, f);
    std::fwrite(&FAISS_STUB_VERSION, sizeof(uint32_t), 1, f);

    // Determine index type
    const auto* flatL2 = dynamic_cast<const IndexFlatL2*>(idx);
    const auto* flatIP = dynamic_cast<const IndexFlatIP*>(idx);
    const auto* ivfpq = dynamic_cast<const IndexIVFPQ*>(idx);

    if (ivfpq) {
        uint32_t type = STUB_IVFPQ;
        std::fwrite(&type, sizeof(uint32_t), 1, f);
        std::fwrite(&idx->d, sizeof(idx_t), 1, f);
        std::fwrite(&idx->ntotal, sizeof(idx_t), 1, f);

        // IVF-PQ specific params
        std::fwrite(&ivfpq->nlist, sizeof(idx_t), 1, f);
        std::fwrite(&ivfpq->pq_m, sizeof(size_t), 1, f);
        std::fwrite(&ivfpq->pq_nbits, sizeof(size_t), 1, f);

        // Vectors
        std::fwrite(ivfpq->xb.data(), sizeof(float),
                    idx->ntotal * idx->d, f);
        // IDs
        std::fwrite(ivfpq->ids.data(), sizeof(idx_t),
                    idx->ntotal, f);

    } else if (flatL2) {
        uint32_t type = STUB_FLAT_L2;
        std::fwrite(&type, sizeof(uint32_t), 1, f);
        std::fwrite(&idx->d, sizeof(idx_t), 1, f);
        std::fwrite(&idx->ntotal, sizeof(idx_t), 1, f);
        std::fwrite(flatL2->xb.data(), sizeof(float),
                    idx->ntotal * idx->d, f);

    } else if (flatIP) {
        uint32_t type = STUB_FLAT_IP;
        std::fwrite(&type, sizeof(uint32_t), 1, f);
        std::fwrite(&idx->d, sizeof(idx_t), 1, f);
        std::fwrite(&idx->ntotal, sizeof(idx_t), 1, f);
        std::fwrite(flatIP->xb.data(), sizeof(float),
                    idx->ntotal * idx->d, f);
    }
}

Index* read_index(const char* fname) {
    FILE* f = std::fopen(fname, "rb");
    if (!f) return nullptr;
    Index* result = read_index(f);
    std::fclose(f);
    return result;
}

Index* read_index(FILE* f) {
    // Read and verify magic
    char magic[4];
    if (std::fread(magic, 1, 4, f) != 4) return nullptr;
    if (std::memcmp(magic, FAISS_STUB_MAGIC, 4) != 0) return nullptr;

    // Read version
    uint32_t version;
    if (std::fread(&version, sizeof(uint32_t), 1, f) != 1) return nullptr;
    if (version != FAISS_STUB_VERSION) return nullptr;

    // Read index type
    uint32_t type;
    if (std::fread(&type, sizeof(uint32_t), 1, f) != 1) return nullptr;

    idx_t dimension, numTotal;
    if (std::fread(&dimension, sizeof(idx_t), 1, f) != 1) return nullptr;
    if (std::fread(&numTotal, sizeof(idx_t), 1, f) != 1) return nullptr;

    if (type == STUB_IVFPQ) {
        idx_t nlist;
        size_t pqM, pqNbits;
        if (std::fread(&nlist, sizeof(idx_t), 1, f) != 1) return nullptr;
        if (std::fread(&pqM, sizeof(size_t), 1, f) != 1) return nullptr;
        if (std::fread(&pqNbits, sizeof(size_t), 1, f) != 1) return nullptr;

        auto* quantizer = new IndexFlatL2(dimension);
        auto* index = new IndexIVFPQ(quantizer, dimension, nlist, pqM, pqNbits);
        index->is_trained = true;

        index->xb.resize(numTotal * dimension);
        if (std::fread(index->xb.data(), sizeof(float),
                       numTotal * dimension, f) !=
            static_cast<size_t>(numTotal * dimension)) {
            delete index;
            delete quantizer;
            return nullptr;
        }

        index->ids.resize(numTotal);
        if (std::fread(index->ids.data(), sizeof(idx_t),
                       numTotal, f) != static_cast<size_t>(numTotal)) {
            delete index;
            delete quantizer;
            return nullptr;
        }

        index->ntotal = numTotal;
        return index;

    } else if (type == STUB_FLAT_L2) {
        auto* index = new IndexFlatL2(dimension);
        index->xb.resize(numTotal * dimension);
        if (std::fread(index->xb.data(), sizeof(float),
                       numTotal * dimension, f) !=
            static_cast<size_t>(numTotal * dimension)) {
            delete index;
            return nullptr;
        }
        index->ntotal = numTotal;
        return index;

    } else if (type == STUB_FLAT_IP) {
        auto* index = new IndexFlatIP(dimension);
        index->xb.resize(numTotal * dimension);
        if (std::fread(index->xb.data(), sizeof(float),
                       numTotal * dimension, f) !=
            static_cast<size_t>(numTotal * dimension)) {
            delete index;
            return nullptr;
        }
        index->ntotal = numTotal;
        return index;
    }

    return nullptr;
}

} // namespace faiss
