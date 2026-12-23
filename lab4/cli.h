#ifndef CLI_H
#define CLI_H

#include "contracts.h"

typedef struct {
    IntegralFn integral;
    PiFn pi_value;
    int implementation;
    void *handle;
} Library;

typedef int (*SwitchFn)(Library *library);

int run_cli(Library *library, SwitchFn switch_library);

#endif
