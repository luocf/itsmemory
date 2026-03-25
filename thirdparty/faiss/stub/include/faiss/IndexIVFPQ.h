#ifndef FAISS_INDEX_IVFPQ_H
#define FAISS_INDEX_IVFPQ_H

#include "Index.h"
#include "IndexFlat.h"
#include <vector>
#include <cstring>

namespace faiss {

// IVF-PQ index stub — provides the same API as real FAISS IndexIVFPQ
// but internally uses brute-force search as a fallback.
//
// When real FAISS is available, this file is not compiled.
struct IndexIVFPQ : Index {
    Index* quantizer;       // coarse quantizer (owned externally)
    idx_t nlist;            // number of inverted lists (Voronoi cells)
    idx_t nprobe;           // number of cells to visit during search
    size_t pq_m;            // number of PQ sub-quantizers
    size_t pq_nbits;        // bits per sub-quantizer code

    // Internal storage (brute-force fallback)
    std::vector<float> xb;
    std::vector<idx_t> ids;

    IndexIVFPQ(Index* quantizer, idx_t dimension, idx_t nlist,
               size_t pqM, size_t pqNbits)
        : Index(dimension, METRIC_L2),
          quantizer(quantizer),
          nlist(nlist),
          nprobe(1),
          pq_m(pqM),
          pq_nbits(pqNbits) {
        is_trained = false;
    }

    IndexIVFPQ()
        : Index(0, METRIC_L2),
          quantizer(nullptr),
          nlist(0),
          nprobe(1),
          pq_m(0),
          pq_nbits(0) {}

    void train(idx_t n, const float* x) override {
        // In stub mode, training just marks the index as trained
        // Real FAISS would build the IVF centroids and PQ codebook
        if (quantizer && !quantizer->is_trained) {
            quantizer->train(n, x);
        }
        is_trained = true;
    }

    void add(idx_t n, const float* x) override {
        size_t oldSize = xb.size();
        xb.resize(oldSize + n * d);
        std::memcpy(xb.data() + oldSize, x, n * d * sizeof(float));

        for (idx_t i = 0; i < n; ++i) {
            ids.push_back(ntotal + i);
        }
        ntotal += n;
    }

    void add_with_ids(idx_t n, const float* x, const idx_t* xids) {
        size_t oldSize = xb.size();
        xb.resize(oldSize + n * d);
        std::memcpy(xb.data() + oldSize, x, n * d * sizeof(float));

        for (idx_t i = 0; i < n; ++i) {
            ids.push_back(xids[i]);
        }
        ntotal += n;
    }

    void search(idx_t n, const float* x, idx_t k,
                float* distances, idx_t* labels) const override;

    void reset() override {
        xb.clear();
        ids.clear();
        ntotal = 0;
    }

    // Remove vectors by ID
    size_t remove_ids(const std::vector<idx_t>& idsToRemove);
};

} // namespace faiss

#endif // FAISS_INDEX_IVFPQ_H
