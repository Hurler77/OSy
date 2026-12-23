#include "ipc.h"
#include "io.h"
#include <signal.h>
#include <sys/wait.h>
#include <time.h>

static volatile sig_atomic_t interrupted = 0;

static void on_signal(int sig) {
    (void)sig;
    interrupted = 1;
}

/* Stop even if a signal arrives while waiting for input. */
static int input_byte(Reader *r, char *c) {
    if (interrupted) return -1;
    if (r->pos == r->size) {
        ssize_t n;
        do { n = read(0, r->data, sizeof r->data); }
        while (n < 0 && errno == EINTR && !interrupted);
        if (n <= 0 || interrupted) return n == 0 ? 0 : -1;
        r->pos = 0;
        r->size = (size_t)n;
    }
    *c = (char)r->data[r->pos++];
    return 1;
}

typedef struct {
    pid_t pid;
    int reaped, status;
} Child;

static int poll_child(Child *c) {
    if (c->reaped) return 1;
    pid_t p;
    do { p = waitpid(c->pid, &c->status, WNOHANG); }
    while (p < 0 && errno == EINTR);
    if (p < 0) return -1;
    if (p == 0) return 0;
    c->reaped = 1;
    return 1;
}

/* Timed wait is still blocking, not busy waiting. On timeout, check liveness.
   If a child crashes or exec fails, the parent cannot hang on an empty sem. */
static int wait_answer(Ipc *ipc, Child *child) {
    while (!interrupted) {
        struct timespec time;
        if (clock_gettime(CLOCK_REALTIME, &time) < 0) return -1;
        ++time.tv_sec;
        if (sem_timedwait(ipc->answer, &time) == 0) return 0;
        if (errno == EINTR) continue;
        if (errno != ETIMEDOUT) return -1;
        int alive = poll_child(child);
        if (alive < 0) return -1;
        if (alive == 1) {
            /* The final reply may have been posted just before exit. */
            int rc;
            do { rc = sem_trywait(ipc->answer); }
            while (rc < 0 && errno == EINTR);
            return rc;
        }
    }
    return -1;
}

static int request(Ipc *ipc, Child *child, char kind, size_t size) {
    ipc->shared->kind = kind;
    ipc->shared->size = size;
    if (sem_post(ipc->request) < 0 || wait_answer(ipc, child) < 0) {
        (void)message(2, "Error: shared memory exchange failed\n");
        return -1;
    }
    return (unsigned char)ipc->shared->status;
}

/* Return 0 to continue, 1 for a fatal error, 2 for division by zero. */
static int handle_reply(int status) {
    switch (status) {
        case 'O': return message(1, "OK\n") < 0;
        case 'I': return message(2, "Error: invalid number or empty line\n") < 0;
        case 'A': return message(2, "Error: result outside float range\n") < 0;
        case 'Z':
            (void)message(2, "Error: division by zero. Both processes stop.\n");
            return 2;
        default:
            (void)message(2, "Error: child I/O or protocol failed\n");
            return 1;
    }
}

static int exchange(Ipc *ipc, Child *child, Reader *input) {
    if (wait_answer(ipc, child) < 0 || ipc->shared->status != 'R') {
        (void)message(2, "Error: child could not start or open output file\n");
        return 1;
    }

    char c = 0;
    size_t used = 0;
    int rc, in_line = 0;
    while ((rc = input_byte(input, &c)) == 1) {
        ipc->shared->data[used++] = c;
        in_line = c != '\n';
        if (used == CHUNK || c == '\n') {
            int reply = request(ipc, child, 'D', used);
            used = 0;
            if (c == '\n') {
                int result = handle_reply(reply);
                if (result) return result;
            } else if (reply != 'C') {
                (void)message(2, "Error: block not acknowledged\n");
                return 1;
            }
        }
    }
    if (rc < 0) {
        (void)message(2, "Error: input interrupted or unreadable\n");
        return 1;
    }
    /* Treat a final line without newline as a complete command. */
    if (in_line) {
        ipc->shared->data[used++] = '\n';
        int result = handle_reply(request(ipc, child, 'D', used));
        if (result) return result;
    }
    return request(ipc, child, 'Q', 0) == 'Q' ? 0 : 1;
}

static int finish_child(Child *child, int result) {
    /* On a fatal error the child may be blocked on request semaphore. */
    if (result == 1 && !child->reaped) {
        if (kill(child->pid, SIGKILL) < 0 && errno != ESRCH)
            (void)message(2, "Error: kill failed\n");
    }
    if (!child->reaped) {
        pid_t p;
        do { p = waitpid(child->pid, &child->status, 0); }
        while (p < 0 && errno == EINTR);
        if (p < 0) {
            (void)message(2, "Error: waitpid failed\n");
            return 1;
        }
    }
    if (result != 1 &&
        (!WIFEXITED(child->status) || WEXITSTATUS(child->status) != result)) {
        (void)message(2, "Error: unexpected child exit status\n");
        return 1;
    }
    return result;
}

int main(void) {
    struct sigaction action = {0};
    action.sa_handler = on_signal;
    if (sigaction(SIGINT, &action, 0) < 0 || sigaction(SIGTERM, &action, 0) < 0) {
        (void)message(2, "Error: sigaction failed\n");
        return 1;
    }

    action.sa_handler = SIG_IGN;
    if (sigaction(SIGPIPE, &action, 0) < 0) {
        (void)message(2, "Error: sigaction SIGPIPE failed\n");
        return 1;
    }

    Reader input = {0};
    char filename[4096], ch = 0;
    size_t len = 0;
    int rc;
    if (message(1, "Output file: ") < 0) return 1;
    while ((rc = input_byte(&input, &ch)) == 1 && ch != '\n') {
        if (ch == '\0' || len == sizeof filename - 1) {
            (void)message(2, "Error: invalid file name\n");
            return 1;
        }
        filename[len++] = ch;
    }
    if (rc < 0 || len == 0) {
        (void)message(2, "Error: cannot read file name\n");
        return 1;
    }
    if (filename[len - 1] == '\r') --len;
    if (!len) return 1;
    filename[len] = '\0';

    Ipc ipc;
    ipc_init(&ipc);
    if (ipc_create(&ipc) < 0 || interrupted) {
        ipc_close(&ipc);
        return 1;
    }

    /* Names are visible while the pair is running, useful for demonstration. */
    if (message(1, "\nSHM: ") < 0 || message(1, ipc.mem_name) < 0 ||
        message(1, "\nREQ: ") < 0 || message(1, ipc.req_name) < 0 ||
        message(1, "\nACK: ") < 0 || message(1, ipc.ans_name) < 0 ||
        message(1, "\n") < 0) {
        ipc_close(&ipc);
        return 1;
    }

    Child child = {0};
    child.pid = fork();
    if (child.pid < 0) {
        (void)message(2, "Error: fork failed\n");
        ipc_close(&ipc);
        return 1;
    }
    if (child.pid == 0) {
        char *args[] = {"./child", filename, ipc.mem_name,
                         ipc.req_name, ipc.ans_name, 0};
        execv(args[0], args);
        (void)message(2, "Error: execv failed\n");
        _exit(1);
    }

    int result = exchange(&ipc, &child, &input);
    result = finish_child(&child, result);
    if (ipc_close(&ipc) < 0) result = 1;
    return result;
}
