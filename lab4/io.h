#ifndef IO_H
#define IO_H

#include <unistd.h>
#include <errno.h>

typedef struct {
    unsigned char data[4096];
    size_t pos, size;
} Reader;

/* read() may return fewer bytes than requested or be interrupted. */
static inline ssize_t read_retry(int fd, void *buf, size_t size) {
    ssize_t n;
    do { n = read(fd, buf, size); } while (n < 0 && errno == EINTR);
    return n;
}

/* Return 1 for a byte, 0 for EOF, -1 for a read error. */
static inline int next_byte(Reader *r, int fd, char *c) {
    if (r->pos == r->size) {
        ssize_t n = read_retry(fd, r->data, sizeof r->data);
        if (n <= 0) return (int)n;
        r->pos = 0;
        r->size = (size_t)n;
    }
    *c = (char)r->data[r->pos++];
    return 1;
}

static inline int write_all(int fd, const void *buf, size_t size) {
    const char *p = buf;
    while (size != 0) {
        ssize_t n = write(fd, p, size);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        p += n;
        size -= (size_t)n;
    }
    return 0;
}

/* No strlen(), printf(), or other standard library routines. */
static inline int message(int fd, const char *s) {
    size_t n = 0;
    while (s[n]) ++n;
    return write_all(fd, s, n);
}

static inline int close_fd(int fd) {
    if (close(fd) == 0) return 0;
    (void)message(STDERR_FILENO, "Error: close failed\n");
    return -1;
}

#endif
