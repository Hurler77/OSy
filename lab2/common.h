#ifndef COMMON_H
#define COMMON_H

#include <unistd.h>
#include <stddef.h>
#include <stdint.h>

void print_text(int fd, const char *s);
void print_u64(uint64_t n);
void print_int(int n);
void fail(const char *s);
void *allocate(size_t bytes);
void release(void *p, size_t bytes);
void thread_check(int rc, const char *what);

#endif
