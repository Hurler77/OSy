#include "common.h"
#include <errno.h>
#include <sys/mman.h>

/* All program output is through write(). */
static void write_all(int fd, const char *buf, size_t n) {
    while (n) {
        ssize_t r = write(fd, buf, n);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) _exit(1);
        buf += r;
        n -= (size_t)r;
    }
}

void print_text(int fd, const char *s) {
    size_t n = 0;
    while (s[n]) ++n;
    write_all(fd, s, n);
}

void print_u64(uint64_t n) {
    char buf[21];
    size_t i = sizeof buf;
    do {
        buf[--i] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    write_all(1, buf + i, sizeof buf - i);
}

void print_int(int n) {
    if (n < 0) {
        print_text(1, "-");
        print_u64((uint64_t)(-(int64_t)n));
    } else print_u64((uint64_t)n);
}

void fail(const char *s) {
    print_text(2, "Error: ");
    print_text(2, s);
    print_text(2, "\n");
    _exit(1);
}

void *allocate(size_t bytes) {
    void *p = mmap(0, bytes, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) fail("mmap");
    return p;
}

void release(void *p, size_t bytes) {
    if (munmap(p, bytes) != 0) fail("munmap");
}

void thread_check(int rc, const char *what) {
    /* POSIX Threads returns an error number directly, not via errno. */
    if (rc != 0) fail(what);
}
