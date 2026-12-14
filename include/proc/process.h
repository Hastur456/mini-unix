#ifndef PROC_H
#define PROC_H

#include <errno.h>
#include <stddef.h>
#include <fs/vfs.h>
#include <context.h>
#include <types.h>

#define OPEN_MAX 32
#define KERNEL_STACK_SIZE 8192

struct vm_space;

typedef enum {
    PROCESS_NEW,
    PROCESS_READY,
    PROCESS_RUNNING,
    PROCESS_BLOCKED,
    PROCESS_ZOMBIE,
    PROCESS_TERMINATED
} process_state_t;

typedef struct process {
    pid_t pid;
    process_state_t state;

    cpu_context_t context;

    void *kernel_stack;
    size_t kernel_stack_size;

    struct vm_space *vm_space;

    file_t *files[OPEN_MAX];

} process_t;

void process_init(process_t *proc, pid_t pid);
process_t *process_create(pid_t pid);
int process_alloc_fd(process_t *proc);
file_t *process_get_file(process_t *proc, int fd);
int process_close_fd(process_t *proc, int fd);

void process_set_current(process_t *proc);
process_t *process_current(void);

#endif
