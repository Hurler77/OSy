CC ?= cc
CFLAGS ?= -std=c11 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic -Werror

.PHONY: all clean test
all: parent child

parent: parent.c io.h
	$(CC) $(CFLAGS) parent.c -o parent

child: child.c io.h
	$(CC) $(CFLAGS) child.c -o child

test: all
	python3 test.py

clean:
	rm -f parent child
