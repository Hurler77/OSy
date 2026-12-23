#include "ipc.h"
#include "io.h"
#include <fcntl.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>

void ipc_init(Ipc *ipc) {
    *ipc = (Ipc){0};
    ipc->shared = MAP_FAILED;
    ipc->request = SEM_FAILED;
    ipc->answer = SEM_FAILED;
}

static int error(const char *text) {
    (void)message(2, text);
    return -1;
}

/* PID + monotonic timestamp; O_EXCL also guards against stale names. */
static int make_names(Ipc *ipc) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) < 0)
        return error("Error: clock_gettime failed\n");
    char base[NAME_SIZE], reversed[24];
    const char prefix[] = "/os3_";
    size_t n = 0, count = 0;
    for (size_t i = 0; prefix[i]; ++i) base[n++] = prefix[i];
    unsigned long pid = (unsigned long)getpid();
    do {
        reversed[count++] = (char)('0' + pid % 10);
        pid /= 10;
    } while (pid);
    while (count) base[n++] = reversed[--count];
    base[n++] = '_';
    uint32_t nonce = (uint32_t)((uint64_t)t.tv_sec * 1000000000U + t.tv_nsec);
    const char digits[] = "0123456789abcdef";
    for (int shift = 28; shift >= 0; shift -= 4)
        base[n++] = digits[(nonce >> shift) & 15U];
    for (size_t i = 0; i < n; ++i) {
        ipc->mem_name[i] = ipc->req_name[i] = ipc->ans_name[i] = base[i];
    }
    ipc->mem_name[n] = ipc->req_name[n] = ipc->ans_name[n] = '_';
    ipc->mem_name[n + 1] = 'm';
    ipc->req_name[n + 1] = 'q';
    ipc->ans_name[n + 1] = 'a';
    ipc->mem_name[n + 2] = ipc->req_name[n + 2] = ipc->ans_name[n + 2] = 0;
    return 0;
}

static int map_region(Ipc *ipc, int fd) {
    ipc->shared = mmap(0, sizeof(Shared), PROT_READ | PROT_WRITE,
                       MAP_SHARED, fd, 0);
    int rc = close_fd(fd);
    if (ipc->shared == MAP_FAILED) return error("Error: mmap failed\n");
    return rc;
}

int ipc_create(Ipc *ipc) {
    if (make_names(ipc) < 0) return -1;
    int fd = shm_open(ipc->mem_name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return error("Error: shm_open create failed\n");
    ipc->own_mem = 1;
    if (ftruncate(fd, (off_t)sizeof(Shared)) < 0) {
        close_fd(fd);
        return error("Error: ftruncate failed\n");
    }
    if (map_region(ipc, fd) < 0) return -1;
    ipc->shared->size = 0;
    ipc->shared->kind = ipc->shared->status = 0;

    ipc->request = sem_open(ipc->req_name, O_CREAT | O_EXCL, 0600, 0);
    if (ipc->request == SEM_FAILED) return error("Error: sem_open request\n");
    ipc->own_req = 1;
    ipc->answer = sem_open(ipc->ans_name, O_CREAT | O_EXCL, 0600, 0);
    if (ipc->answer == SEM_FAILED) return error("Error: sem_open answer\n");
    ipc->own_ans = 1;
    return 0;
}

int ipc_connect(Ipc *ipc, const char *mem, const char *req, const char *ans) {
    int fd = shm_open(mem, O_RDWR, 0);
    if (fd < 0) return error("Error: shm_open connect failed\n");
    struct stat s;
    if (fstat(fd, &s) < 0 || s.st_size != (off_t)sizeof(Shared)) {
        close_fd(fd);
        return error("Error: invalid shared memory size\n");
    }
    if (map_region(ipc, fd) < 0) return -1;
    ipc->request = sem_open(req, 0);
    if (ipc->request == SEM_FAILED) return error("Error: sem_open request\n");
    ipc->answer = sem_open(ans, 0);
    if (ipc->answer == SEM_FAILED) return error("Error: sem_open answer\n");
    return 0;
}

/* Only the process that successfully created an object unlinks its name. */
int ipc_close(Ipc *ipc) {
    int result = 0;
    if (ipc->shared != MAP_FAILED && munmap(ipc->shared, sizeof(Shared)) < 0)
        result = error("Error: munmap failed\n");
    if (ipc->request != SEM_FAILED && sem_close(ipc->request) < 0)
        result = error("Error: sem_close request failed\n");
    if (ipc->answer != SEM_FAILED && sem_close(ipc->answer) < 0)
        result = error("Error: sem_close answer failed\n");
    if (ipc->own_req && sem_unlink(ipc->req_name) < 0)
        result = error("Error: sem_unlink request failed\n");
    if (ipc->own_ans && sem_unlink(ipc->ans_name) < 0)
        result = error("Error: sem_unlink answer failed\n");
    if (ipc->own_mem && shm_unlink(ipc->mem_name) < 0)
        result = error("Error: shm_unlink failed\n");
    return result;
}

int sem_wait_retry(sem_t *sem) {
    int rc;
    do { rc = sem_wait(sem); } while (rc < 0 && errno == EINTR);
    return rc;
}

int send_status(Ipc *ipc, char status) {
    ipc->shared->status = status;
    if (sem_post(ipc->answer) < 0) return error("Error: sem_post answer\n");
    return 0;
}
