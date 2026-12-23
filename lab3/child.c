#include "ipc.h"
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

/* Parser state survives across shared-memory chunks. */
typedef struct {
    char token[128];
    size_t len;
    int first, too_long;
    char status;
    float result;
} Parser;

static void reset(Parser *p) {
    p->len = 0; p->first = 1; p->too_long = 0;
    p->status = 'O'; p->result = 0;
}

static void consume_token(Parser *p) {
    if (!p->len && !p->too_long) return;
    p->token[p->len] = '\0';
    float x;
    if (p->too_long || parse_float(p->token, &x) < 0) {
        if (p->status != 'Z') p->status = 'I';
    } else if (p->first) {
        p->result = x;
    } else if (x == 0) {
        p->status = 'Z';
    } else if (p->status == 'O') {
        long double q = (long double)p->result / x;
        if (q > FLT_MAX || q < -FLT_MAX) p->status = 'A';
        else {
            p->result /= x;
            if (q != 0 && p->result == 0) p->status = 'A';
        }
    }
    p->first = 0;
    p->len = 0;
    p->too_long = 0;
}

/* Process a block without limiting the number of values in a line.
   C acknowledges a partial line; one other status ends a full command. */
static char consume_block(Parser *p, const Shared *s, int fd) {
    for (size_t i = 0; i < s->size; ++i) {
        char c = s->data[i];
        if (!space(c) && c != '\n') {
            if (c == '\0' || p->len == sizeof p->token - 1) p->too_long = 1;
            else p->token[p->len++] = c;
            continue;
        }
        consume_token(p);
        if (c == '\n') {
            if (i + 1 != s->size) return 'E';
            if (p->first) p->status = 'I';
            if (p->status == 'O' && save_float(fd, p->result) < 0)
                p->status = 'E';
            char reply = p->status;
            reset(p);
            return reply;
        }
    }
    return 'C';
}

/* This wait blocks until the parent posts a request semaphore. */
static int process(Ipc *ipc, int fd) {
    Parser p = {0};
    reset(&p);
    if (send_status(ipc, 'R') < 0) {
        close_fd(fd);
        return 1;
    }
    while (sem_wait_retry(ipc->request) == 0) {
        const Shared *s = ipc->shared;
        char reply;
        if (s->kind == 'Q' && s->size == 0 &&
            p.first && !p.len && !p.too_long) {
            reply = 'Q';
        } else if (s->kind == 'D' && s->size > 0 && s->size <= CHUNK) {
            reply = consume_block(&p, s, fd);
        } else {
            reply = 'E';
        }
        int done = reply == 'Q' || reply == 'Z' || reply == 'E';
        if (done && close_fd(fd) < 0) reply = 'E';
        if (send_status(ipc, reply) < 0) {
            if (!done) close_fd(fd);
            return 1;
        }
        if (done) return reply == 'Q' ? 0 : reply == 'Z' ? 2 : 1;
    }
    (void)message(2, "Error: sem_wait request failed\n");
    close_fd(fd);
    (void)send_status(ipc, 'E');
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 5) {
        (void)message(2, "Error: use parent to launch child\n");
        return 1;
    }
    Ipc ipc;
    ipc_init(&ipc);
    if (ipc_connect(&ipc, argv[2], argv[3], argv[4]) < 0) {
        ipc_close(&ipc);
        return 1;
    }
    /* Unlike shared memory, this is a regular result file. */
    int fd = open(argv[1], O_WRONLY | O_CREAT | O_TRUNC | O_NONBLOCK, 0644);
    int result;
    if (fd < 0) {
        (void)send_status(&ipc, 'E');
        result = 1;
    } else {
        result = process(&ipc, fd);
    }
    if (ipc_close(&ipc) < 0) result = 1;
    return result;
}
