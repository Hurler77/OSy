#ifndef IPC_H
#define IPC_H

#include <semaphore.h>
#include <stddef.h>

#define CHUNK 4096
#define NAME_SIZE 64

typedef struct {
    size_t size;
    char kind;        /* D = data, Q = end of input */
    char status;      /* R, C, O, I, A, Z, E, Q */
    char data[CHUNK];
} Shared;

typedef struct {
    Shared *shared;
    sem_t *request, *answer;
    char mem_name[NAME_SIZE], req_name[NAME_SIZE], ans_name[NAME_SIZE];
    int own_mem, own_req, own_ans;
} Ipc;

void ipc_init(Ipc *ipc);
int ipc_create(Ipc *ipc);
int ipc_connect(Ipc *ipc, const char *mem, const char *req, const char *ans);
int ipc_close(Ipc *ipc);
int sem_wait_retry(sem_t *sem);
int send_status(Ipc *ipc, char status);

#endif
