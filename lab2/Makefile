CC ?= cc
CFLAGS ?= -std=c11 -D_POSIX_C_SOURCE=200809L -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -O2 -Wall -Wextra -Wpedantic -Werror
LDLIBS ?= -pthread

.PHONY: all clean test bench
all: timsort

timsort: main.c common.c timsort.c parallel.c common.h timsort.h
	$(CC) $(CFLAGS) -pthread main.c common.c timsort.c parallel.c -o $@ $(LDLIBS)

test: all
	python3 test.py

bench: all
	python3 benchmark.py

clean:
	rm -f timsort
