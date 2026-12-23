#include "cli.h"

/* The linker resolves the two contract symbols via libcontracts1.so. */
int main(void) {
    Library lib = {sin_integral, pi, 1, 0};
    return run_cli(&lib, 0);
}
