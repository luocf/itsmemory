// ============================================================
// OpenMP shim for platforms without OpenMP support (e.g. macOS Apple Clang)
// ============================================================
// Provides no-op stubs for all OpenMP runtime functions used by FAISS.
// This allows FAISS to compile and run in single-threaded mode.
// ============================================================

#ifndef OMP_SHIM_H
#define OMP_SHIM_H

#ifdef __cplusplus
extern "C" {
#endif

static inline int omp_get_thread_num(void) { return 0; }
static inline int omp_get_max_threads(void) { return 1; }
static inline int omp_get_num_threads(void) { return 1; }
static inline void omp_set_num_threads(int num_threads) { (void)num_threads; }
static inline int omp_get_num_procs(void) { return 1; }
static inline int omp_in_parallel(void) { return 0; }
static inline void omp_set_dynamic(int dynamic_threads) { (void)dynamic_threads; }
static inline int omp_get_dynamic(void) { return 0; }
static inline void omp_set_nested(int nested) { (void)nested; }
static inline int omp_get_nested(void) { return 0; }
static inline double omp_get_wtime(void) { return 0.0; }
static inline double omp_get_wtick(void) { return 1e-6; }

// OpenMP lock stubs
typedef int omp_lock_t;
typedef int omp_nest_lock_t;

static inline void omp_init_lock(omp_lock_t *lock) { (void)lock; }
static inline void omp_destroy_lock(omp_lock_t *lock) { (void)lock; }
static inline void omp_set_lock(omp_lock_t *lock) { (void)lock; }
static inline void omp_unset_lock(omp_lock_t *lock) { (void)lock; }
static inline int omp_test_lock(omp_lock_t *lock) { (void)lock; return 1; }

static inline void omp_init_nest_lock(omp_nest_lock_t *lock) { (void)lock; }
static inline void omp_destroy_nest_lock(omp_nest_lock_t *lock) { (void)lock; }
static inline void omp_set_nest_lock(omp_nest_lock_t *lock) { (void)lock; }
static inline void omp_unset_nest_lock(omp_nest_lock_t *lock) { (void)lock; }
static inline int omp_test_nest_lock(omp_nest_lock_t *lock) { (void)lock; return 1; }

#ifdef __cplusplus
}
#endif

// Disable OpenMP pragmas — the compiler will ignore unknown pragmas
// with a warning, but we suppress warnings for third-party code anyway.

#endif // OMP_SHIM_H
