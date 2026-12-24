#include "allocator.h"
#include "platform.h"

#define CHECK(expr) do { if (!(expr)) { (void)out("FAIL: " #expr "\n"); return -1; } } while (0)
#define TEST_BYTES (4U * 1024U * 1024U)

static int basic(Allocator *a) {
    CHECK(alloc(a, 0) == NULL);
    CHECK(alloc(a, SIZE_MAX) == NULL);
    CHECK(allocator_free(a, NULL) == 0);
    unsigned char *p = alloc(a, 17), *q = alloc(a, 1000), *r = alloc(a, 10000);
    CHECK(p && q && r);
    CHECK((uintptr_t)p % 16 == 0 && (uintptr_t)q % 16 == 0 &&
          (uintptr_t)r % 16 == 0);
    for (size_t i = 0; i < 17; ++i) p[i] = 123;
    for (size_t i = 0; i < 1000; ++i) q[i] = 45;
    for (size_t i = 0; i < 10000; ++i) r[i] = 67;
    for (size_t i = 0; i < 17; ++i) CHECK(p[i] == 123);
    for (size_t i = 0; i < 1000; ++i) CHECK(q[i] == 45);
    for (size_t i = 0; i < 10000; ++i) CHECK(r[i] == 67);
    CHECK(allocator_stats(a).live_blocks == 3);
    CHECK(!allocator_free(a, q) && !allocator_free(a, p) && !allocator_free(a, r));
    CHECK(!allocator_stats(a).live_blocks && !allocator_stats(a).live_reserved);
    return 0;
}
static int best_semantics(Allocator *a) {
    void *x = alloc(a, 200), *guard1 = alloc(a, 32);
    void *y = alloc(a, 400), *guard2 = alloc(a, 32);
    CHECK(x && guard1 && y && guard2);
    CHECK(!allocator_free(a, x) && !allocator_free(a, y));
    void *z = alloc(a, 180);
    CHECK(z == x); /* 200-byte hole wins over 400 and remaining arena. */
    CHECK(!allocator_free(a, z) && !allocator_free(a, guard1) &&
          !allocator_free(a, guard2));
    x = alloc(a, 128); y = alloc(a, 128); guard1 = alloc(a, 32);
    CHECK(x && y && guard1);
    CHECK(!allocator_free(a, x) && !allocator_free(a, y));
    z = alloc(a, 250);
    CHECK(z == x); /* cannot fit into either individual block */
    CHECK(!allocator_free(a, z) && !allocator_free(a, guard1));
    return 0;
}
static int mk_semantics(Allocator *a, size_t page) {
    AllocatorStats before = allocator_stats(a);
    void *x = alloc(a, 17), *y = alloc(a, 19);
    CHECK(x && y && (uintptr_t)y - (uintptr_t)x == 32);
    CHECK(allocator_stats(a).cached_pages == before.cached_pages + 1);
    CHECK(allocator_stats(a).live_reserved == 64);
    CHECK(!allocator_free(a, x));
    void *z = alloc(a, 20);
    CHECK(z == x); /* same bucket, LIFO reuse */
    CHECK(!allocator_free(a, z) && !allocator_free(a, y));
    CHECK(allocator_stats(a).cached_pages == before.cached_pages + 1);

    x = alloc(a, page + 1);
    CHECK(x && allocator_stats(a).live_reserved == 2 * page);
    CHECK(!allocator_free(a, x));
    z = alloc(a, page + 1);
    CHECK(z == x && !allocator_free(a, z));
    size_t cached = allocator_stats(a).cached_pages;
    size_t free_before = allocator_stats(a).free_pages;
    x = alloc(a, 2 * page + 1); y = alloc(a, 3 * page + 1);
    CHECK(x && y && allocator_stats(a).live_reserved == 7 * page);
    CHECK(allocator_stats(a).free_pages == free_before - 7);
    CHECK(!allocator_free(a, x) && !allocator_free(a, y));
    CHECK(allocator_stats(a).cached_pages == cached &&
          allocator_stats(a).free_pages == free_before);
    z = alloc(a, 6 * page + 1);
    CHECK(z == x && !allocator_free(a, z)); /* contiguous page run reused */
    return 0;
}
static int stress(Allocator *a) {
    enum { SLOTS = 128, OPS = 15000 };
    unsigned char *ptr[SLOTS] = {0};
    size_t sizes[SLOTS] = {0};
    uint32_t rng = UINT32_C(0xa41f1993);
    for (unsigned op = 0; op < OPS; ++op) {
        size_t k = random_next(&rng) % SLOTS;
        if (ptr[k]) {
            for (size_t i = 0; i < sizes[k]; ++i) CHECK(ptr[k][i] == (unsigned char)(k + 1));
            CHECK(!allocator_free(a, ptr[k]));
            ptr[k] = NULL;
        } else {
            size_t n = 1 + random_next(&rng) % 12000;
            unsigned char *p = alloc(a, n);
            CHECK(p && (uintptr_t)p % 16 == 0);
            for (size_t j = 0; j < SLOTS; ++j) {
                if (ptr[j]) CHECK((uintptr_t)p + n <= (uintptr_t)ptr[j] ||
                                (uintptr_t)ptr[j] + sizes[j] <= (uintptr_t)p);
            }
            ptr[k] = p; sizes[k] = n;
            for (size_t i = 0; i < n; ++i) p[i] = (unsigned char)(k + 1);
        }
    }
    for (size_t k = 0; k < SLOTS; ++k)
        if (ptr[k]) {
            for (size_t i = 0; i < sizes[k]; ++i) CHECK(ptr[k][i] == (unsigned char)(k + 1));
            CHECK(!allocator_free(a, ptr[k]));
        }
    CHECK(allocator_stats(a).live_blocks == 0 && allocator_stats(a).live_reserved == 0);
    return 0;
}
static int exhaustion(Allocator *a) {
    void *p[1024];
    size_t n = 0;
    while (n < 1024 && (p[n] = alloc(a, 10000))) ++n;
    CHECK(n > 0 && n < 1024);
    CHECK(alloc(a, 10000) == NULL);
    void *saved = p[--n];
    CHECK(!allocator_free(a, saved));
    void *again = alloc(a, 10000);
    CHECK(again && !allocator_free(a, again));
    while (n) CHECK(!allocator_free(a, p[--n]));
    CHECK(!allocator_stats(a).live_blocks);
    return 0;
}
static int run(Algorithm kind, int (*test)(Allocator *), const char *label,
               size_t page) {
    void *m = arena_map(TEST_BYTES, page);
    if (!m) return -1;
    Allocator *a = createMemoryAllocator(m, TEST_BYTES, kind, page);
    int rc = a ? test(a) : -1;
    if (munmap(m, TEST_BYTES)) rc = -1;
    if (rc) return -1;
    return out("PASS ") || out(kind == BEST_FIT ? "best_fit " : "mckusick_karels ") ||
        out(label) || out("\n");
}
static int mk_wrapper(Allocator *a) { return mk_semantics(a, system_page()); }
int main(void) {
    size_t page = system_page();
    if (!page) return 1;
    for (Algorithm k = BEST_FIT; k <= MCKUSICK_KARELS; ++k)
        if (run(k, basic, "basic / alignment / payload", page) ||
            run(k, stress, "15000 random operations / overlap / payload", page) ||
            run(k, exhaustion, "exhaustion / reuse", page)) return 1;
    if (run(BEST_FIT, best_semantics, "best-fit selection / coalescing", page) ||
        run(MCKUSICK_KARELS, mk_wrapper, "bins / cutoff / page-run reuse", page))
        return 1;
    return out("8/8 test groups passed\n") != 0;
}
