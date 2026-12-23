#include "io.h"
#include <signal.h>
#include <sys/wait.h>

static int receive_status(int fd, char *status) {
    return read_retry(fd, status, 1) == 1 ? 0 : -1;
}

/* One reply for one completed command; no next command before the reply. */
static int handle_reply(int fd) {
    char status;
    if (receive_status(fd, &status) < 0) {
        (void)message(2, "Error: child disconnected\n");
        return 1;
    }
    switch (status) {
        case 'O': return message(1, "OK\n") < 0;
        case 'I': return message(2, "Error: invalid number or empty line\n") < 0;
        case 'A': return message(2, "Error: result outside float range\n") < 0;
        case 'Z':
            (void)message(2, "Error: division by zero. Both processes stop.\n");
            return 2;
        default:
            (void)message(2, "Error: child I/O failed\n");
            return 1;
    }
}

static int exchange(int to_child, int from_child, Reader *input) {
    char status;
    if (receive_status(from_child, &status) < 0 || status != 'R') {
        (void)message(2, "Error: child could not start or open output file\n");
        return 1;
    }
    char buf[4096], c = 0;
    size_t used = 0;
    int rc, in_line = 0;
    while ((rc = next_byte(input, STDIN_FILENO, &c)) == 1) {
        buf[used++] = c;
        in_line = c != '\n';
        if (used == sizeof buf || c == '\n') {
            if (write_all(to_child, buf, used) < 0) {
                (void)message(2, "Error: write to pipe1 failed\n");
                return 1;
            }
            used = 0;
        }
        if (c == '\n') {
            int reply = handle_reply(from_child);
            if (reply) return reply;
        }
    }
    if (rc < 0) {
        (void)message(2, "Error: read from stdin failed\n");
        return 1;
    }
    /* Treat a final line without a newline as a complete command. */
    if (in_line) {
        if (write_all(to_child, buf, used) < 0 ||
            write_all(to_child, "\n", 1) < 0) {
            (void)message(2, "Error: write to pipe1 failed\n");
            return 1;
        }
        return handle_reply(from_child);
    }
    return 0;
}

int main(void) {
    Reader input = {0};
    char filename[4096], c = 0;
    size_t len = 0;
    int rc;

    if (message(1, "Output file: ") < 0) return 1;
    while ((rc = next_byte(&input, STDIN_FILENO, &c)) == 1 && c != '\n') {
        if (c == '\0' || len == sizeof filename - 1) {
            (void)message(2, "Error: invalid file name\n");
            return 1;
        }
        filename[len++] = c;
    }
    if (rc < 0 || len == 0) {
        (void)message(2, "Error: cannot read file name\n");
        return 1;
    }
    if (filename[len - 1] == '\r') --len;
    if (len == 0) return 1;
    filename[len] = '\0';

    /* Handle a closed pipe as an EPIPE error, not process termination. */
    struct sigaction action = {0};
    action.sa_handler = SIG_IGN;
    if (sigaction(SIGPIPE, &action, 0) < 0) {
        (void)message(2, "Error: sigaction failed\n");
        return 1;
    }

    int pipe1[2], pipe2[2];
    if (pipe(pipe1) < 0) {
        (void)message(2, "Error: pipe1 failed\n");
        return 1;
    }
    if (pipe(pipe2) < 0) {
        (void)message(2, "Error: pipe2 failed\n");
        close_fd(pipe1[0]); close_fd(pipe1[1]);
        return 1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        (void)message(2, "Error: fork failed\n");
        close_fd(pipe1[0]); close_fd(pipe1[1]);
        close_fd(pipe2[0]); close_fd(pipe2[1]);
        return 1;
    }
    if (pid == 0) {
        /* Child receives commands on stdin, sends statuses on stdout. */
        if (close_fd(pipe1[1]) < 0 || close_fd(pipe2[0]) < 0 ||
            dup2(pipe1[0], STDIN_FILENO) < 0 ||
            dup2(pipe2[1], STDOUT_FILENO) < 0 ||
            close_fd(pipe1[0]) < 0 || close_fd(pipe2[1]) < 0) {
            (void)message(2, "Error: child redirection failed\n");
            _exit(1);
        }
        char *args[] = {"./child", filename, 0};
        execv(args[0], args);
        (void)message(2, "Error: execv failed\n");
        _exit(1);
    }

    int failed = close_fd(pipe1[0]) < 0;
    if (close_fd(pipe2[1]) < 0) failed = 1;
    int result = failed ? 1 : exchange(pipe1[1], pipe2[0], &input);
    if (close_fd(pipe1[1]) < 0) result = 1;
    /* Closing pipe1 delivers EOF. Reap the child even on errors. */
    if (close_fd(pipe2[0]) < 0) result = 1;
    int child_status;
    pid_t waited;
    do { waited = waitpid(pid, &child_status, 0); }
    while (waited < 0 && errno == EINTR);
    if (waited < 0) {
        (void)message(2, "Error: waitpid failed\n");
        return 1;
    }
    if (!WIFEXITED(child_status) || WEXITSTATUS(child_status) != result) {
        (void)message(2, "Error: unexpected child exit status\n");
        return 1;
    }
    return result;
}
