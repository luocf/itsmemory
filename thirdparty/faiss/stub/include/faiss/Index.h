#ifndef FAISS_INDEX_H
#define FAISS_INDEX_H

#include <cstdint>
#include <string>

namespace faiss {

using idx_t = int64_t;

enum MetricType {
    METRIC_INNER_PRODUCT = 0,
    METRIC_L2 = 1
};

// Abstract base class for all FAISS indexes
struct Index {
    idx_t d;                // vector dimension
    idx_t ntotal;           // total number of indexed vectors
    bool verbose;           // verbosity level
    bool is_trained;        // set if the Index does not require training
    MetricType metric_type; // type of metric

    explicit Index(idx_t dimension = 0, MetricType metric = METRIC_L2)
        : d(dimension), ntotal(0), verbose(false),
          is_trained(false), metric_type(metric) {}

    virtual ~Index() = default;

    virtual void train(idx_t n, const float* x) = 0;

    virtual void add(idx_t n, const float* x) = 0;

    virtual void search(idx_t n, const float* x, idx_t k,
                        float* distances, idx_t* labels) const = 0;

    virtual void reset() = 0;
};

} // namespace faiss

#endif // FAISS_INDEX_H
