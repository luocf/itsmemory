#ifndef FAISS_INDEX_FLAT_H
#define FAISS_INDEX_FLAT_H

#include "Index.h"
#include <vector>
#include <cstring>

namespace faiss {

// Flat (brute-force) L2 index — used as quantizer for IVF indexes
struct IndexFlatL2 : Index {
    std::vector<float> xb;  // stored vectors, size ntotal * d

    explicit IndexFlatL2(idx_t dimension)
        : Index(dimension, METRIC_L2) {
        is_trained = true;
    }

    IndexFlatL2() : Index(0, METRIC_L2) { is_trained = true; }

    void train(idx_t /*n*/, const float* /*x*/) override {
        // Flat index needs no training
    }

    void add(idx_t n, const float* x) override {
        size_t oldSize = xb.size();
        xb.resize(oldSize + n * d);
        std::memcpy(xb.data() + oldSize, x, n * d * sizeof(float));
        ntotal += n;
    }

    void search(idx_t n, const float* x, idx_t k,
                float* distances, idx_t* labels) const override;

    void reset() override {
        xb.clear();
        ntotal = 0;
    }
};

// Flat inner-product index
struct IndexFlatIP : Index {
    std::vector<float> xb;

    explicit IndexFlatIP(idx_t dimension)
        : Index(dimension, METRIC_INNER_PRODUCT) {
        is_trained = true;
    }

    IndexFlatIP() : Index(0, METRIC_INNER_PRODUCT) { is_trained = true; }

    void train(idx_t /*n*/, const float* /*x*/) override {}

    void add(idx_t n, const float* x) override {
        size_t oldSize = xb.size();
        xb.resize(oldSize + n * d);
        std::memcpy(xb.data() + oldSize, x, n * d * sizeof(float));
        ntotal += n;
    }

    void search(idx_t n, const float* x, idx_t k,
                float* distances, idx_t* labels) const override;

    void reset() override {
        xb.clear();
        ntotal = 0;
    }
};

} // namespace faiss

#endif // FAISS_INDEX_FLAT_H
