#include "cli.h"
#include "io.h"
#include <dlfcn.h>

/* This executable is not linked against either contract library. */
static const char *paths[] = {"./libcontracts1.so", "./libcontracts2.so"};

static void loader_error(const char *text, const char *detail) {
    (void)message(2, text);
    if (detail) {
        (void)message(2, ": ");
        (void)message(2, detail);
    }
    (void)message(2, "\n");
}

static int close_library(void *handle) {
    if (dlclose(handle) == 0) return 0;
    loader_error("Error: dlclose", dlerror());
    return -1;
}

/* POSIX defines dlsym for function symbols. On Linux the pointer
   representations match; copy their bytes without a libc memcpy call. */
_Static_assert(sizeof(IntegralFn) == sizeof(void *), "pointer size mismatch");
_Static_assert(sizeof(PiFn) == sizeof(void *), "pointer size mismatch");

static void copy_symbol(void *destination, void *symbol, size_t size) {
    unsigned char *dst = destination;
    const unsigned char *src = (const unsigned char *)&symbol;
    for (size_t i = 0; i < size; ++i) dst[i] = src[i];
}

static void *lookup(void *handle, const char *name) {
    (void)dlerror();
    void *symbol = dlsym(handle, name);
    const char *error = dlerror();
    if (error || !symbol) {
        loader_error("Error: dlsym", error ? error : name);
        return 0;
    }
    return symbol;
}

static int load_library(int which, Library *lib) {
    void *handle = dlopen(paths[which - 1], RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        loader_error("Error: dlopen", dlerror());
        return -1;
    }
    void *integral = lookup(handle, "sin_integral");
    void *pi_symbol = lookup(handle, "pi");
    if (!integral || !pi_symbol) {
        close_library(handle);
        return -1;
    }
    lib->handle = handle;
    lib->implementation = which;
    copy_symbol(&lib->integral, integral, sizeof lib->integral);
    copy_symbol(&lib->pi_value, pi_symbol, sizeof lib->pi_value);
    return 0;
}

/* First open and resolve the new library. Only then close the old one.
   A failed switch leaves the current implementation available. */
static int switch_library(Library *lib) {
    Library next = {0};
    if (load_library(3 - lib->implementation, &next) < 0) return -1;
    if (close_library(lib->handle) < 0) {
        close_library(next.handle);
        return -1;
    }
    *lib = next;
    return 0;
}

int main(void) {
    Library lib = {0};
    if (load_library(1, &lib) < 0) return 1;
    int result = run_cli(&lib, switch_library);
    if (close_library(lib.handle) < 0) result = 1;
    return result;
}
