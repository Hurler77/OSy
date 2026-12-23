#include "cli.h"
#include "io.h"
#include "numeric.h"

static int digit(char c) { return c >= '0' && c <= '9'; }
static int space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\v' || c == '\f';
}

/* Decimal number with optional sign, decimal point and e/E exponent.
   Parse without strtof(), scanf() or other library functions. */
static int parse_float(const char *s, float *out) {
    int neg = 0, digits = 0, point = 0, exponent = 0;
    long double value = 0;
    if (*s == '+' || *s == '-') neg = *s++ == '-';
    while (digit(*s) || (*s == '.' && !point)) {
        if (*s == '.') point = 1;
        else {
            value = value * 10 + (*s - '0');
            ++digits;
            if (point) --exponent;
        }
        ++s;
    }
    if (!digits) return -1;
    if (*s == 'e' || *s == 'E') {
        ++s;
        int eneg = 0, e = 0;
        if (*s == '+' || *s == '-') eneg = *s++ == '-';
        if (!digit(*s)) return -1;
        while (digit(*s)) {
            if (e < 1000) e = e * 10 + (*s - '0');
            if (e > 1000) e = 1000;
            ++s;
        }
        exponent += eneg ? -e : e;
    }
    if (*s) return -1;
    if (value != 0) {
        if (exponent > 100 || exponent < -200) return -1;
        while (exponent > 0) { value *= 10; --exponent; }
        while (exponent < 0) { value /= 10; ++exponent; }
    }
    if (value > FLT_MAX) return -1;
    float f = (float)value;
    if (value != 0 && f == 0) return -1;
    *out = neg ? -f : f;
    return 0;
}

/* Print 9 significant decimal digits (enough for float round-trip).
   Use ordinary notation when practical, scientific notation otherwise. */
static int save_float(int fd, float value) {
    char buf[64], d[9];
    size_t n = 0;
    long double x = value;
    if (x == 0) return write_all(fd, "0\n", 2);
    if (x < 0) { buf[n++] = '-'; x = -x; }
    int exp = 0;
    while (x >= 10) { x /= 10; ++exp; }
    while (x < 1) { x *= 10; --exp; }
    unsigned int m = (unsigned int)(x * 100000000 + 0.5L);
    if (m == 1000000000U) { m /= 10; ++exp; }
    for (int i = 8; i >= 0; --i) {
        d[i] = (char)('0' + m % 10);
        m /= 10;
    }
    int count = 9;
    while (count > 1 && d[count - 1] == '0') --count;
    if (exp >= -4 && exp < 9) {
        if (exp < 0) {
            buf[n++] = '0'; buf[n++] = '.';
            for (int i = -1; i > exp; --i) buf[n++] = '0';
            for (int i = 0; i < count; ++i) buf[n++] = d[i];
        } else {
            for (int i = 0; i <= exp || i < count; ++i) {
                if (i == exp + 1) buf[n++] = '.';
                buf[n++] = i < count ? d[i] : '0';
            }
        }
    } else {
        buf[n++] = d[0];
        if (count > 1) {
            buf[n++] = '.';
            for (int i = 1; i < count; ++i) buf[n++] = d[i];
        }
        buf[n++] = 'e';
        buf[n++] = exp < 0 ? '-' : '+';
        if (exp < 0) exp = -exp;
        if (exp >= 10) buf[n++] = (char)('0' + exp / 10);
        buf[n++] = (char)('0' + exp % 10);
    }
    buf[n++] = '\n';
    return write_all(fd, buf, n);
}

/* A complete command is at most 511 bytes; discard oversized input lines. */
static int read_line(Reader *reader, char *line, size_t cap) {
    size_t n = 0;
    int rc, invalid = 0, seen = 0;
    char c = 0;
    while ((rc = next_byte(reader, STDIN_FILENO, &c)) == 1) {
        seen = 1;
        if (c == '\n') break;
        if (c == '\0' || n == cap - 1) invalid = 1;
        else line[n++] = c;
    }
    if (rc < 0) return -1;
    if (!seen && rc == 0) return 0;
    line[n] = '\0';
    return invalid ? -2 : 1;
}

static size_t split(char *line, char **args, size_t cap) {
    size_t n = 0;
    while (*line) {
        while (space(*line)) ++line;
        if (!*line) break;
        if (n == cap) return cap + 1;
        args[n++] = line;
        while (*line && !space(*line)) ++line;
        if (*line) *line++ = '\0';
    }
    return n;
}

static int equal(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static int parse_k(const char *s, int *out) {
    if (*s == '+') ++s;
    if (!*s) return -1;
    int n = 0;
    for (; *s; ++s) {
        if (!digit(*s)) return -1;
        int d = *s - '0';
        if (n > (MAX_STEPS - d) / 10) return -1;
        n = n * 10 + d;
    }
    if (!valid_pi(n)) return -1;
    *out = n;
    return 0;
}

static int describe(const Library *lib) {
    return message(1, lib->implementation == 1
        ? "Implementation 1: left rectangles / Leibniz\n"
        : "Implementation 2: trapezoids / Wallis\n");
}

static int diagnostic(const char *s) { return message(2, s) < 0; }

int run_cli(Library *lib, SwitchFn switch_library) {
    if (describe(lib) < 0 ||
        message(1, "Commands: 1 a b e | 2 k | 0 (switch in program2) | EOF\n") < 0)
        return 1;
    Reader reader = {0};
    char line[512];
    int rc;
    while ((rc = read_line(&reader, line, sizeof line)) != 0) {
        if (rc == -1) return diagnostic("Error: read failed\n"), 1;
        if (rc == -2) {
            if (diagnostic("Error: invalid or oversized command\n")) return 1;
            continue;
        }
        char *args[5];
        size_t n = split(line, args, 5);
        if (!n) continue;
        if (n == 1 && equal(args[0], "0")) {
            if (!switch_library) {
                if (diagnostic("Error: switching is only available in program2\n"))
                    return 1;
            } else if (switch_library(lib) == 0) {
                if (describe(lib) < 0) return 1;
            }
            continue;
        }
        float result;
        if (n == 4 && equal(args[0], "1")) {
            float a, b, e;
            if (parse_float(args[1], &a) < 0 || parse_float(args[2], &b) < 0 ||
                parse_float(args[3], &e) < 0 || !valid_integral(a, b, e)) {
                if (diagnostic("Error: invalid integral arguments\n")) return 1;
                continue;
            }
            result = lib->integral(a, b, e);
        } else if (n == 2 && equal(args[0], "2")) {
            int k;
            if (parse_k(args[1], &k) < 0) {
                if (diagnostic("Error: k must be in 1..10000000\n")) return 1;
                continue;
            }
            result = lib->pi_value(k);
        } else {
            if (diagnostic("Error: expected 1 a b e, 2 k or 0\n")) return 1;
            continue;
        }
        if (!finite_float(result)) {
            if (diagnostic("Error: function returned an invalid result\n")) return 1;
            continue;
        }
        if (message(1, "Result: ") < 0 || save_float(1, result) < 0) return 1;
    }
    return 0;
}
