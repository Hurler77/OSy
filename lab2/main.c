#include "timsort.h"
#include "common.h"
#include <time.h>
#include <errno.h>
#include <limits.h>

#define MAX_SIZE 64000000U
#define MAX_THREADS 1024U

static int equal(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static uint64_t number(const char *s, uint64_t max) {
    uint64_t v = 0;
    if (!*s) fail("empty number");
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') fail("expected unsigned integer");
        unsigned d = (unsigned)(*s - '0');
        if (d > max || v > (max - d) / 10) fail("number out of range");
        v = v * 10 + d;
    }
    return v;
}

static uint32_t next_random(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *state = x;
}

static void fill(int *a, size_t n, uint32_t seed, const char *pattern) {
    for (size_t i = 0; i < n; ++i) {
        if (equal(pattern, "random"))
            a[i] = (int)(next_random(&seed) & 0x7fffffffU) - 1073741824;
        else if (equal(pattern, "duplicates"))
            a[i] = (int)(next_random(&seed) % 31) - 15;
        else if (equal(pattern, "sorted")) a[i] = (int)i;
        else if (equal(pattern, "reverse")) a[i] = (int)(n - i);
        else if (equal(pattern, "runs")) {
            size_t j = i % 4096, block = i / 4096;
            a[i] = (int)((block % 17) * 2048 +
                          (block % 2 ? 4095 - j : j));
        } else fail("unknown pattern");
    }
}

/* Buffered integer input. Negative values and INT_MIN are supported. */
typedef struct { char buf[4096]; size_t pos, len; } Reader;
static int next_char(Reader *r) {
    if (r->pos == r->len) {
        ssize_t got;
        do { got = read(0, r->buf, sizeof r->buf); }
        while (got < 0 && errno == EINTR);
        if (got < 0) fail("read");
        if (!got) return -1;
        r->len = (size_t)got;
        r->pos = 0;
    }
    return (unsigned char)r->buf[r->pos++];
}
static int space(int c) {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t' ||
           c == '\v' || c == '\f';
}
static void read_array(int *a, size_t n) {
    Reader r = {0};
    int c = next_char(&r);
    for (size_t i = 0; i < n; ++i) {
        while (space(c)) c = next_char(&r);
        int neg = c == '-';
        if (c == '-' || c == '+') c = next_char(&r);
        if (c < '0' || c > '9') fail("missing or invalid integer");
        uint64_t x = 0, max = (uint64_t)INT_MAX + (unsigned)neg;
        while (c >= '0' && c <= '9') {
            unsigned d = (unsigned)(c - '0');
            if (x > (max - d) / 10) fail("integer outside int range");
            x = x * 10 + d;
            c = next_char(&r);
        }
        if (c != -1 && !space(c)) fail("invalid integer delimiter");
        a[i] = neg ? (int)(-(int64_t)x) : (int)x;
    }
}

/* A commutative checksum plus ordered scan catches typical data loss.
   Exact equality to a reference sort is checked by external tests. */
static uint64_t checksum(const int *a, size_t n) {
    uint64_t total = 0;
    for (size_t i = 0; i < n; ++i) {
        uint64_t x = (uint32_t)a[i];
        x ^= x >> 16;
        x *= 0x9e3779b97f4a7c15ULL;
        x ^= x >> 29;
        total += x;
    }
    return total;
}

static uint64_t timestamp(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) < 0) fail("clock_gettime");
    return (uint64_t)t.tv_sec * 1000000000U + (uint64_t)t.tv_nsec;
}

static void help(void) {
    print_text(1, "Usage: ./timsort --size N [--seq | --threads P]\n");
    print_text(1, "  [--seed S] [--pattern random|runs|sorted|reverse|duplicates]\n");
    print_text(1, "  [--input] [--print] [--observe SECONDS]\n");
    print_text(1, "N: 1..64000000; P: 1..1024; --input reads N integers.\n");
    print_text(1, "Observe mode includes a pause; not for benchmarking.\n");
}

int main(int argc, char **argv) {
    size_t n = 0, threads = 0;
    uint32_t seed = 123456789;
    int input = 0, show = 0;
    unsigned observe = 0;
    const char *pattern = "random";
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (equal(arg, "--help")) { help(); return 0; }
        if (equal(arg, "--seq")) threads = 0;
        else if (equal(arg, "--input")) input = 1;
        else if (equal(arg, "--print")) show = 1;
        else {
            if (++i == argc) fail("missing argument value");
            if (equal(arg, "--size")) n = (size_t)number(argv[i], MAX_SIZE);
            else if (equal(arg, "--threads")) {
                threads = (size_t)number(argv[i], MAX_THREADS);
                if (!threads) fail("threads must be positive");
            } else if (equal(arg, "--seed")) {
                seed = (uint32_t)number(argv[i], UINT32_MAX);
                if (!seed) fail("seed must be positive");
            } else if (equal(arg, "--pattern")) pattern = argv[i];
            else if (equal(arg, "--observe"))
                observe = (unsigned)number(argv[i], 60);
            else fail("unknown option; use --help");
        }
    }
    if (!n) fail("--size must be positive");
    if (observe && !threads) fail("--observe requires --threads");

    int *a = allocate(n * sizeof *a), *tmp = allocate(n * sizeof *tmp);
    if (input) read_array(a, n);
    else fill(a, n, seed, pattern);
    /* Touch scratch pages before timing in both modes. */
    for (size_t i = 0; i < n; ++i) tmp[i] = a[i];
    uint64_t before = checksum(a, n);
    uint64_t start = timestamp();
    if (threads) parallel_timsort(a, tmp, n, threads, observe);
    else timsort(a, tmp, n);
    uint64_t elapsed = timestamp() - start;

    for (size_t i = 1; i < n; ++i)
        if (a[i - 1] > a[i]) fail("array is not sorted");
    if (checksum(a, n) != before) fail("checksum mismatch");
    print_text(1, "SIZE="); print_u64(n);
    print_text(1, "\nTHREADS="); print_u64(threads ? threads : 1);
    print_text(1, "\nTIME_NS="); print_u64(elapsed);
    print_text(1, "\nOK\n");
    if (show) {
        print_text(1, "ARRAY=");
        for (size_t i = 0; i < n; ++i) {
            if (i) print_text(1, " ");
            print_int(a[i]);
        }
        print_text(1, "\n");
    }
    release(tmp, n * sizeof *tmp);
    release(a, n * sizeof *a);
    return 0;
}
