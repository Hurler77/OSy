CC ?= cc
CFLAGS ?= -std=c11 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic -Werror
LDLIBS ?= -pthread -lrt

.PHONY: all clean test
all: parent child

parent: parent.c ipc.c ipc.h io.h
	$(CC) $(CFLAGS) parent.c ipc.c -o parent $(LDLIBS)

child: child.c ipc.c ipc.h io.h
	$(CC) $(CFLAGS) child.c ipc.c -o child $(LDLIBS)

test: all
	python3 test.py

clean:
	rm -f parent child
