CC ?= cc
CFLAGS ?= -std=c11 -D_DEFAULT_SOURCE -O2 -fno-builtin -Wall -Wextra -Wpedantic -Werror
.PHONY: all test bench trace clean
all: allocator_demo allocator_tests
allocator_demo: allocator.c allocator.h bench.c platform.h
	$(CC) $(CFLAGS) allocator.c bench.c -o $@
allocator_tests: allocator.c allocator.h test.c platform.h
	$(CC) $(CFLAGS) allocator.c test.c -o $@
test: allocator_tests
	./allocator_tests
bench: allocator_demo
	./allocator_demo bench
trace: allocator_demo
	mkdir -p results
	strace -f -o results/strace.log ./allocator_demo demo
clean:
	rm -f allocator_demo allocator_tests
