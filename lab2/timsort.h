#ifndef TIMSORT_H
#define TIMSORT_H

#include <stddef.h>

void timsort(int *a, int *tmp, size_t n);
void merge_runs(int *a, int *tmp, size_t lo, size_t mid, size_t hi);
void parallel_timsort(int *a, int *tmp, size_t n, size_t threads,
                      unsigned observe_seconds);

#endif
