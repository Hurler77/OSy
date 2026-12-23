#include "io.h"
#include <fcntl.h>
#include <float.h>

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

static int reply(char status) { return write_all(STDOUT_FILENO, &status, 1); }

/* Process one line, token by token, without limiting the number of values.
   Token length is capped at 127 characters; no line-size limit. */
static int process(int fd) {
    Reader input = {0};
    char token[128], c = 0, status = 'O';
    size_t len = 0;
    int first = 1, too_long = 0, rc;
    float result = 0;
    while ((rc = next_byte(&input, STDIN_FILENO, &c)) == 1) {
        if (!space(c) && c != '\n') {
            if (c == '\0' || len == sizeof token - 1) too_long = 1;
            else token[len++] = c;
            continue;
        }
        if (len || too_long) {
            token[len] = '\0';
            float x;
            if (too_long || parse_float(token, &x) < 0) {
                if (status != 'Z') status = 'I';
            } else if (first) {
                result = x;
            } else if (x == 0) {
                status = 'Z';  /* Includes negative zero. */
            } else if (status == 'O') {
                long double q = (long double)result / x;
                if (q > FLT_MAX || q < -FLT_MAX) status = 'A';
                else {
                    result /= x;  /* Each division uses float arithmetic. */
                    if (q != 0 && result == 0) status = 'A';
                }
            }
            first = 0;
            len = 0;
            too_long = 0;
        }
        if (c == '\n') {
            if (first) status = 'I';
            if (status == 'O' && save_float(fd, result) < 0)
                status = 'E';
            if (reply(status) < 0) return 1;
            if (status == 'Z') return 2;
            if (status == 'E') return 1;
            status = 'O';
            first = 1;
        }
    }
    if (rc < 0 || !first || len || too_long) {
        (void)reply('E');
        return 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 2) { (void)reply('E'); return 1; }
    int fd = open(argv[1], O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { (void)reply('E'); return 1; }
    int result = reply('R') < 0 ? 1 : process(fd);
    if (close_fd(fd) < 0) result = 1;
    return result;
}
