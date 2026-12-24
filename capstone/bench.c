#include "allocator.h"
#include "platform.h"

#define N 4096U
#define TRIALS 7U
#define BENCH_BYTES (16U * 1024U * 1024U)
#define CAP_BYTES (8U * 1024U * 1024U)
#define CAP_SLOTS (CAP_BYTES / 16U)

static size_t initial[N], refill[N / 2], order[N];
static void *slots[CAP_SLOTS];
static const char *names[] = {"best_fit", "mckusick_karels"};
static const char *workloads[] = {"small64", "mixed", "large10000"};

static size_t sample(unsigned workload, uint32_t *rng) {
    if (workload == 0) return 64;
    if (workload == 2) return 10000;
    uint32_t r = random_next(rng);
    if ((r & 7U) == 0) return 8193U + r % 8192U;
    return 17U + r % 2048U;
}
static void prepare(unsigned workload) {
    uint32_t rng = UINT32_C(0x59218931);
    for (size_t i = 0; i < N; ++i) {
        initial[i] = sample(workload, &rng);
        order[i] = i;
    }
    for (size_t i = 0; i < N / 2; ++i) refill[i] = sample(workload, &rng);
    for (size_t i = N - 1; i > 0; --i) {
        size_t j = random_next(&rng) % (i + 1);
        size_t t = order[i]; order[i] = order[j]; order[j] = t;
    }
}
static int field(uint64_t value) { return out(",") || number(value); }
static int benchmark_one(Algorithm kind, unsigned workload, unsigned trial,
                         size_t page) {
    size_t bytes = workload == 2 ? 64U * 1024U * 1024U : BENCH_BYTES;
    void *memory = arena_map(bytes, page);
    if (!memory) return -1;
    Allocator *a = createMemoryAllocator(memory, bytes, kind, page);
    if (!a) { (void)munmap(memory, bytes); return -1; }
    uint64_t start, end, at = 0, ft = 0;
    size_t payload = 0, peak = 0, reserved = 0;
    int rc = -1;
    if (now_ns(&start)) goto done;
    for (size_t i = 0; i < N; ++i) {
        slots[i] = alloc(a, initial[i]);
        if (!slots[i]) goto done;
    }
    if (now_ns(&end)) goto done;
    at += end - start;
    for (size_t i = 0; i < N; ++i) payload += initial[i];
    peak = payload; reserved = allocator_stats(a).live_reserved;

    if (now_ns(&start)) goto done;
    for (size_t i = 0; i < N / 2; ++i)
        if (allocator_free(a, slots[order[i]])) goto done;
    if (now_ns(&end)) goto done;
    ft += end - start;
    for (size_t i = 0; i < N / 2; ++i) payload -= initial[order[i]];

    if (now_ns(&start)) goto done;
    for (size_t i = 0; i < N / 2; ++i) {
        slots[order[i]] = alloc(a, refill[i]);
        if (!slots[order[i]]) goto done;
    }
    if (now_ns(&end)) goto done;
    at += end - start;
    for (size_t i = 0; i < N / 2; ++i) payload += refill[i];
    if (payload > peak) {
        peak = payload; reserved = allocator_stats(a).live_reserved;
    }

    if (now_ns(&start)) goto done;
    for (size_t i = 0; i < N; ++i)
        if (allocator_free(a, slots[order[i]])) goto done;
    if (now_ns(&end)) goto done;
    ft += end - start;

    AllocatorStats s = allocator_stats(a);
    if (s.live_blocks || s.live_reserved) goto done;
    rc = 0;
    if (trial != 0 &&
        (out(workloads[workload]) || out(",") || out(names[kind]) ||
         field(trial) || field(N + N / 2) || field(N + N / 2) ||
         field(at) || field(ft) || field(peak) || field(reserved) ||
         field(bytes) || field(s.cached_pages) || field(s.free_pages) ||
         out("\n"))) rc = -1;
done:
    if (munmap(memory, bytes)) rc = -1;
    return rc;
}
static int benchmark(size_t page) {
    if (out("workload,algorithm,trial,alloc_ops,free_ops,alloc_ns,free_ns,"
            "peak_payload,peak_reserved,arena_bytes,cached_pages,free_pages\n")) return -1;
    for (unsigned w = 0; w < 3; ++w) {
        prepare(w);
        for (unsigned r = 0; r <= TRIALS; ++r) {
            Algorithm first = r % 2 ? MCKUSICK_KARELS : BEST_FIT;
            Algorithm second = first == BEST_FIT ? MCKUSICK_KARELS : BEST_FIT;
            if (benchmark_one(first, w, r, page) ||
                benchmark_one(second, w, r, page)) return -1;
        }
    }
    return 0;
}
static size_t capacity_size(unsigned w, uint32_t *rng) {
    if (w == 0) return 64;
    if (w == 1) return 100;
    if (w == 2) return sample(1, rng);
    return 10000;
}
static int capacity(size_t page) {
    static const char *label[] = {"small64", "small100", "mixed", "large10000"};
    if (out("workload,algorithm,count,payload,reserved,arena_bytes,"
            "managed_bytes,cached_pages,free_pages\n")) return -1;
    for (unsigned w = 0; w < 4; ++w) {
        for (Algorithm kind = BEST_FIT; kind <= MCKUSICK_KARELS; ++kind) {
            void *memory = arena_map(CAP_BYTES, page);
            if (!memory) return -1;
            Allocator *a = createMemoryAllocator(memory, CAP_BYTES, kind, page);
            if (!a) { (void)munmap(memory, CAP_BYTES); return -1; }
            uint32_t rng = UINT32_C(0x59218931);
            size_t count = 0, payload = 0;
            while (count < CAP_SLOTS) {
                size_t n = capacity_size(w, &rng);
                slots[count] = alloc(a, n);
                if (!slots[count]) break;
                payload += n;
                ++count;
            }
            AllocatorStats s = allocator_stats(a);
            int rc = out(label[w]) || out(",") || out(names[kind]) ||
                field(count) || field(payload) || field(s.live_reserved) ||
                field(s.arena_bytes) || field(s.managed_bytes) ||
                field(s.cached_pages) || field(s.free_pages) || out("\n");
            while (count) if (allocator_free(a, slots[--count])) rc = 1;
            if (allocator_stats(a).live_blocks || allocator_stats(a).live_reserved)
                rc = 1;
            if (munmap(memory, CAP_BYTES) || rc) return -1;
        }
    }
    return 0;
}
static int demo(size_t page) {
    for (Algorithm kind = BEST_FIT; kind <= MCKUSICK_KARELS; ++kind) {
        size_t bytes = 64 * page;
        if (out("Algorithm: ") || out(names[kind]) ||
            out("\nMapping arena bytes: ") || number(bytes) || out("\n")) return -1;
        void *memory = arena_map(bytes, page);
        if (!memory) return -1;
        Allocator *a = createMemoryAllocator(memory, bytes, kind, page);
        if (!a) { (void)munmap(memory, bytes); return -1; }
        void *p[3] = {NULL, NULL, NULL};
        size_t sizes[3] = {64, 100, 2 * page + 1};
        int rc = 0;
        for (unsigned i = 0; i < 3; ++i) {
            p[i] = alloc(a, sizes[i]);
            if (!p[i]) { rc = -1; break; }
            ((unsigned char *)p[i])[0] = (unsigned char)(i + 1);
            AllocatorStats s = allocator_stats(a);
            if (out("alloc bytes: ") || number(sizes[i]) ||
                out(", live reserved: ") || number(s.live_reserved) ||
                out("\n")) { rc = -1; break; }
        }
        for (unsigned i = 0; i < 3; ++i) {
            if (p[i] && (allocator_free(a, p[i]) || out("free OK\n"))) rc = -1;
        }
        AllocatorStats s = allocator_stats(a);
        if (out("live blocks: ") || number(s.live_blocks) ||
            out(", cached pages: ") || number(s.cached_pages) ||
            out("\nUnmapping arena\n")) rc = -1;
        if (munmap(memory, bytes) || rc || s.live_blocks) return -1;
    }
    return 0;
}
int main(int argc, char **argv) {
    size_t page = system_page();
    if (!page || argc != 2) {
        (void)out("Usage: allocator_demo demo|bench|capacity\n");
        return 1;
    }
    int rc;
    if (equal(argv[1], "demo")) rc = demo(page);
    else if (equal(argv[1], "bench")) rc = benchmark(page);
    else if (equal(argv[1], "capacity")) rc = capacity(page);
    else { (void)out("Unknown mode\n"); return 1; }
    if (rc) { (void)out("ERROR: experiment failed\n"); return 1; }
    return 0;
}
