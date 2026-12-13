#include <proc/process.h>

static process_t *current_process = NULL;

process_t *process_current(void) {
    return current_process;
}

void process_set_current(process_t *proc) {
    current_process = proc;
}

void process_init(process_t *proc) {
    if (!proc)
        return;

    proc->pid = 0;
    proc->state = PROCESS_NEW;

    proc->context = (cpu_context_t){0};

    proc->kernel_stack = NULL;
    proc->vm_space = NULL;

    for (int i = 0; i < OPEN_MAX; i++) {
        proc->files[i] = NULL;
    }
}

int process_alloc_fd(process_t *proc) {
    if (!proc)
        return -EINVAL;

    for (int i = 0; i < OPEN_MAX; i++) {
        if (proc->files[i] == NULL)
            return i;
    }

    return -EMFILE;
}

file_t *process_get_file(process_t *proc, int fd) {
    if (!proc)
        return NULL;

    if (fd < 0 || fd >= OPEN_MAX)
        return NULL;

    return proc->files[fd];
}

int process_close_fd(process_t *proc, int fd) {
    if (!proc)
        return -EINVAL;

    if (fd < 0 || fd >= OPEN_MAX)
        return -EINVAL;

    file_t *file = proc->files[fd];

    if (!file)
        return -EBADF;

    proc->files[fd] = NULL;

    file_close(file);
    
    return 0;
}
