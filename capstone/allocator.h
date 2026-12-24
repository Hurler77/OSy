#ifndef ALLOCATOR_H
#define ALLOCATOR_H
#include <stddef.h>

typedef enum { BEST_FIT, MCKUSICK_KARELS } Algorithm;
typedef struct Allocator Allocator;

typedef struct {
    size_t arena_bytes, managed_bytes, live_reserved, live_blocks;
    size_t cached_pages, free_pages;
} AllocatorStats;

/* realMemory must be a writable, page-aligned arena; no additional mapping. */
Allocator *createMemoryAllocator(void *realMemory, size_t memory_size,
                                 Algorithm algorithm, size_t page_size);
void *alloc(Allocator *allocator, size_t block_size);
/* NULL is a no-op. Other arguments must be live pointers from this allocator.
   The prefixed name avoids collision with the C library free(). */
int allocator_free(Allocator *allocator, void *block);
AllocatorStats allocator_stats(const Allocator *allocator);
#endif
