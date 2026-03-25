#ifndef FAISS_INDEX_IO_H
#define FAISS_INDEX_IO_H

#include "Index.h"
#include <cstdio>
#include <string>

namespace faiss {

// Write index to file
void write_index(const Index* idx, const char* fname);
void write_index(const Index* idx, FILE* f);

// Read index from file — returns a heap-allocated Index
// Caller takes ownership
Index* read_index(const char* fname);
Index* read_index(FILE* f);

} // namespace faiss

#endif // FAISS_INDEX_IO_H
