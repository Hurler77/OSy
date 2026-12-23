CC ?= cc
CFLAGS ?= -std=c11 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic -Werror

.PHONY: all clean test inspect
all: libcontracts1.so libcontracts2.so program1 program2

libcontracts1.so: contract1.c contracts.h numeric.h
	$(CC) $(CFLAGS) -fPIC -shared -Wl,-soname,libcontracts1.so contract1.c -o $@

libcontracts2.so: contract2.c contracts.h numeric.h
	$(CC) $(CFLAGS) -fPIC -shared -Wl,-soname,libcontracts2.so contract2.c -o $@

program1: program1.c cli.c cli.h io.h contracts.h numeric.h libcontracts1.so
	$(CC) $(CFLAGS) program1.c cli.c -L. -lcontracts1 -Wl,-rpath,'$$ORIGIN' -o $@

program2: program2.c cli.c cli.h io.h contracts.h numeric.h
	$(CC) $(CFLAGS) program2.c cli.c -ldl -o $@

test: all
	python3 test.py

inspect: all
	readelf -d program1 | grep -E 'NEEDED|RUNPATH'
	readelf -d program2 | grep -E 'NEEDED|RUNPATH'
	nm -D --defined-only libcontracts1.so
	nm -D --defined-only libcontracts2.so

clean:
	rm -f program1 program2 libcontracts1.so libcontracts2.so
