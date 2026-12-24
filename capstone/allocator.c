#include "allocator.h"
#include <stdint.h>
#include <stddef.h>

#define ALIGN 16U
#define NBINS 32U
#define USED ((size_t)1)
_Static_assert(_Alignof(max_align_t) <= ALIGN, "alignment unsupported");

typedef struct Block Block;
struct Block {
    size_t size_flags, prev_size;
    Block *prev_free, *next_free;
};
_Static_assert(sizeof(Block) % ALIGN == 0, "block header alignment");

typedef enum { PAGE_FREE, PAGE_SMALL, PAGE_LARGE, PAGE_TAIL } PageKind;
typedef struct {
    size_t run;
    unsigned kind, bin;
} Page;
typedef struct FreeNode { struct FreeNode *next; } FreeNode;

struct Allocator {
    Algorithm algorithm;
    unsigned char *arena, *pool;
    size_t arena_bytes, managed_bytes, page_size, page_count;
    size_t live_blocks, live_reserved, cached_pages, free_pages;
    Block *free_head;
    Page *pages;
    FreeNode *buckets[NBINS];
};

static size_t align_up(size_t n, size_t a) {
    return (n + a - 1) & ~(a - 1);
}
static size_t block_size(const Block *b) {
    return b->size_flags & ~(size_t)(ALIGN - 1);
}
static Block *next_block(const Allocator *a, Block *b) {
    unsigned char *p = (unsigned char *)b + block_size(b);
    return p == a->pool + a->managed_bytes ? NULL : (Block *)p;
}
static void unlink_block(Allocator *a, Block *b) {
    if (b->prev_free) b->prev_free->next_free = b->next_free;
    else a->free_head = b->next_free;
    if (b->next_free) b->next_free->prev_free = b->prev_free;
    b->prev_free = b->next_free = NULL;
}
static void push_block(Allocator *a, Block *b) {
    b->prev_free = NULL;
    b->next_free = a->free_head;
    if (a->free_head) a->free_head->prev_free = b;
    a->free_head = b;
}
static void update_next(Allocator *a, Block *b) {
    Block *n = next_block(a, b);
    if (n) n->prev_size = block_size(b);
}
static void *best_alloc(Allocator *a, size_t n) {
    if (n > SIZE_MAX - sizeof(Block) - ALIGN) return NULL;
    size_t need = align_up(n + sizeof(Block), ALIGN);
    Block *best = NULL;
    for (Block *b = a->free_head; b; b = b->next_free) {
        size_t size = block_size(b);
        if (size >= need && (!best || size < block_size(best))) {
            best = b;
            if (size == need) break;
        }
    }
    if (!best) return NULL;
    size_t old = block_size(best);
    unlink_block(a, best);
    if (old - need >= sizeof(Block) + ALIGN) {
        best->size_flags = need | USED;
        Block *rest = (Block *)((unsigned char *)best + need);
        rest->size_flags = old - need;
        rest->prev_size = need;
        push_block(a, rest);
        update_next(a, rest);
    } else {
        best->size_flags = old | USED;
        update_next(a, best);
    }
    a->live_reserved += block_size(best);
    ++a->live_blocks;
    return best + 1;
}
static int best_free(Allocator *a, void *p) {
    uintptr_t offset = (uintptr_t)p - (uintptr_t)a->pool;
    if (offset < sizeof(Block) || offset >= a->managed_bytes ||
        offset % ALIGN != 0) return -1;
    Block *b = (Block *)p - 1;
    if (!(b->size_flags & USED)) return -1;
    size_t size = block_size(b), header_offset = offset - sizeof(Block);
    if (size < sizeof(Block) + ALIGN || size > a->managed_bytes - header_offset)
        return -1;
    a->live_reserved -= size;
    --a->live_blocks;
    b->size_flags = size;
    Block *next = next_block(a, b);
    if (next && !(next->size_flags & USED)) {
        unlink_block(a, next);
        b->size_flags += block_size(next);
    }
    if (b->prev_size) {
        Block *prev = (Block *)((unsigned char *)b - b->prev_size);
        if (!(prev->size_flags & USED)) {
            unlink_block(a, prev);
            prev->size_flags += block_size(b);
            b = prev;
        }
    }
    update_next(a, b);
    push_block(a, b);
    return 0;
}

/* First-fit contiguous page run. Adjacent free pages form a run implicitly. */
static size_t find_pages(const Allocator *a, size_t count) {
    size_t run = 0;
    for (size_t i = 0; i < a->page_count; ++i) {
        if (a->pages[i].kind == PAGE_FREE) {
            if (++run == count) return i + 1 - count;
        } else run = 0;
    }
    return a->page_count;
}
static void mark_run(Allocator *a, size_t start, size_t count,
                     PageKind kind, unsigned bin) {
    a->pages[start] = (Page){count, kind, bin};
    for (size_t i = 1; i < count; ++i)
        a->pages[start + i] = (Page){start, PAGE_TAIL, bin};
    a->free_pages -= count;
}
static void *mk_alloc(Allocator *a, size_t n) {
    if (n <= 2 * a->page_size) {
        size_t slot = ALIGN;
        unsigned bin = 0;
        while (slot < n) { slot *= 2; ++bin; }
        if (!a->buckets[bin]) {
            size_t count = slot > a->page_size ? slot / a->page_size : 1;
            size_t start = find_pages(a, count);
            if (start == a->page_count) return NULL;
            mark_run(a, start, count, PAGE_SMALL, bin);
            a->cached_pages += count;
            unsigned char *page = a->pool + start * a->page_size;
            for (size_t i = count * a->page_size; i != 0; i -= slot) {
                FreeNode *node = (FreeNode *)(page + i - slot);
                node->next = a->buckets[bin];
                a->buckets[bin] = node;
            }
        }
        FreeNode *node = a->buckets[bin];
        a->buckets[bin] = node->next;
        a->live_reserved += slot;
        ++a->live_blocks;
        return node;
    }
    if (n > a->managed_bytes) return NULL;
    size_t count = 1 + (n - 1) / a->page_size;
    size_t start = find_pages(a, count);
    if (start == a->page_count) return NULL;
    mark_run(a, start, count, PAGE_LARGE, 0);
    a->live_reserved += count * a->page_size;
    ++a->live_blocks;
    return a->pool + start * a->page_size;
}
static int mk_free(Allocator *a, void *p) {
    uintptr_t offset = (uintptr_t)p - (uintptr_t)a->pool;
    if (offset >= a->managed_bytes) return -1;
    size_t index = offset / a->page_size;
    Page *d = &a->pages[index];
    if (d->kind == PAGE_SMALL) {
        size_t slot = (size_t)ALIGN << d->bin;
        if ((offset % a->page_size) % slot != 0) return -1;
        FreeNode *node = p;
        node->next = a->buckets[d->bin];
        a->buckets[d->bin] = node;
        a->live_reserved -= slot;
    } else if (d->kind == PAGE_LARGE && offset % a->page_size == 0) {
        size_t count = d->run;
        for (size_t i = 0; i < count; ++i)
            a->pages[index + i] = (Page){0, PAGE_FREE, 0};
        a->free_pages += count;
        a->live_reserved -= count * a->page_size;
    } else return -1;
    --a->live_blocks;
    return 0;
}

Allocator *createMemoryAllocator(void *memory, size_t bytes,
                                 Algorithm kind, size_t page_size) {
    if (!memory || (kind != BEST_FIT && kind != MCKUSICK_KARELS) ||
        page_size < ALIGN || page_size > ((size_t)ALIGN << (NBINS - 2)) ||
        (page_size & (page_size - 1)) || (uintptr_t)memory % page_size ||
        bytes < page_size * 2 || bytes % page_size ||
        bytes < sizeof(Allocator) + sizeof(Block) + ALIGN)
        return NULL;
    Allocator *a = memory;
    *a = (Allocator){0};
    a->algorithm = kind;
    a->arena = memory;
    a->arena_bytes = bytes;
    a->page_size = page_size;
    size_t header = align_up(sizeof *a, ALIGN);
    if (kind == BEST_FIT) {
        a->pool = a->arena + header;
        a->managed_bytes = bytes - header;
        Block *first = (Block *)a->pool;
        *first = (Block){a->managed_bytes, 0, NULL, NULL};
        a->free_head = first;
    } else {
        /* Reserve room for descriptors of every potential page, then align
           the actual page arena. Metadata counts against the same budget. */
        size_t max_pages = bytes / page_size;
        if (max_pages > (bytes - header) / sizeof(Page)) return NULL;
        size_t meta = header + max_pages * sizeof(Page);
        if (meta > SIZE_MAX - (page_size - 1)) return NULL;
        size_t start = align_up(meta, page_size);
        if (start >= bytes) return NULL;
        a->pages = (Page *)(a->arena + header);
        a->pool = a->arena + start;
        a->managed_bytes = bytes - start;
        a->page_count = a->managed_bytes / page_size;
        a->free_pages = a->page_count;
        for (size_t i = 0; i < a->page_count; ++i)
            a->pages[i] = (Page){0, PAGE_FREE, 0};
    }
    return a;
}
void *alloc(Allocator *a, size_t n) {
    if (!a || n == 0 || n > a->managed_bytes) return NULL;
    return a->algorithm == BEST_FIT ? best_alloc(a, n) : mk_alloc(a, n);
}
int allocator_free(Allocator *a, void *p) {
    if (!a) return -1;
    if (!p) return 0;
    return a->algorithm == BEST_FIT ? best_free(a, p) : mk_free(a, p);
}
AllocatorStats allocator_stats(const Allocator *a) {
    return (AllocatorStats){a->arena_bytes, a->managed_bytes, a->live_reserved,
                            a->live_blocks, a->cached_pages, a->free_pages};
}
