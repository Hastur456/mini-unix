#include <proc/process.h>

static process_t *current_process = NULL;

process_t *process_current(void) {
    return current_process;
}

void process_set_current(process_t *proc) {
    current_process = proc;
}

void process_init(process_t *process, pid_t pid)
{
    if (!process)
        return;

    process->pid = pid;
    process->state = PROCESS_READY;

    memset(&process->context, 0, sizeof(cpu_context_t));

    process->kernel_stack = NULL;
    process->kernel_stack_size = 0;

    process->vm_space = NULL;

    for (size_t i = 0; i < OPEN_MAX; i++)
        process->files[i] = NULL;
}

process_t *process_create(pid_t pid)
{
    process_t *process = kmalloc(sizeof(process_t));

    if (!process)
        return NULL;

    process_init(process, pid);

    process->vm_space = vm_space_create();

    if (!process->vm_space)
        goto fail;

    process->kernel_stack = kmalloc(KERNEL_STACK_SIZE);

    if (!process->kernel_stack)
        goto fail;

    process->kernel_stack_size = KERNEL_STACK_SIZE;

    return process;

fail:
    if (process->vm_space)
        vm_space_destroy(process->vm_space);

    kfree(process);

    return NULL;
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
