#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <proc/syscalls.h>
#include <proc/syscalls_numbers.h>
#include <lib/assert.h>

extern process_t kernel_proc;

static interrupt_handler_t registered_handler;
static uint8_t registered_vector;

static int mock_read_result;
static int mock_write_result;
static int mock_open_result;
static int mock_close_result;
static int mock_create_result;

static int read_calls;
static int write_calls;
static int open_calls;
static int close_calls;
static int create_calls;

static int last_fd;
static int last_flags;
static size_t last_count;
static const char *last_path;
static void *last_buffer;

static void reset_mocks(void)
{
    mock_read_result = 0;
    mock_write_result = 0;
    mock_open_result = 0;
    mock_close_result = 0;
    mock_create_result = 0;

    read_calls = 0;
    write_calls = 0;
    open_calls = 0;
    close_calls = 0;
    create_calls = 0;

    last_fd = -1;
    last_flags = 0;
    last_count = 0;
    last_path = NULL;
    last_buffer = NULL;

    for (int i = 0; i < OPEN_MAX; i++)
        kernel_proc.files[i] = NULL;
}

void interrupt_register_handler(
    uint8_t vector,
    interrupt_handler_t handler)
{
    registered_vector = vector;
    registered_handler = handler;
}

ssize_t vfs_read(
    process_t *proc,
    int fd,
    void *buf,
    size_t count)
{
    (void)proc;

    read_calls++;
    last_fd = fd;
    last_buffer = buf;
    last_count = count;

    return mock_read_result;
}

ssize_t vfs_write(
    process_t *proc,
    int fd,
    const void *buf,
    size_t count)
{
    (void)proc;

    write_calls++;
    last_fd = fd;
    last_buffer = (void *)buf;
    last_count = count;

    return mock_write_result;
}

int vfs_open(process_t *proc, const char *path, int flags)
{
    (void)proc;

    open_calls++;
    last_path = path;
    last_flags = flags;

    return mock_open_result;
}

int vfs_close(process_t *proc, int fd)
{
    (void)proc;

    close_calls++;
    last_fd = fd;

    return mock_close_result;
}

int vfs_create(process_t *proc, const char *path, vnode_t **result)
{
    (void)proc;

    create_calls++;
    last_path = path;

    if (result)
        *result = NULL;

    return mock_create_result;
}

static void test_syscalls_init(void)
{
    reset_mocks();

    registered_handler = NULL;
    registered_vector = 0;

    syscalls_init();

    ASSERT(registered_handler == syscall_dispatch);
    ASSERT(registered_vector == SYSCALL_VECTOR);
}

static void test_sys_read_success(void)
{
    reset_mocks();

    char buffer[32] = {0};

    sys_args_t args = {
        .read = {
            .fd = 3,
            .buf = buffer,
            .len = sizeof(buffer)
        }
    };

    int retval = -1;

    mock_read_result = 15;

    int err = sys_read(&kernel_proc, &args, &retval);

    ASSERT(err == 0);
    ASSERT(retval == 15);
    ASSERT(read_calls == 1);
    ASSERT(last_fd == 3);
    ASSERT(last_buffer == buffer);
    ASSERT(last_count == sizeof(buffer));
}

static void test_sys_read_zero_bytes(void)
{
    reset_mocks();

    char buffer[8];

    sys_args_t args = {
        .read = {
            .fd = 0,
            .buf = buffer,
            .len = sizeof(buffer)
        }
    };

    int retval = -1;

    mock_read_result = 0;

    ASSERT(sys_read(&kernel_proc, &args, &retval) == 0);
    ASSERT(retval == 0);
    ASSERT(read_calls == 1);
}

static void test_sys_read_null_buffer(void)
{
    reset_mocks();

    sys_args_t args = {
        .read = {
            .fd = 0,
            .buf = NULL,
            .len = 10
        }
    };

    int retval = 0;

    ASSERT(sys_read(&kernel_proc, &args, &retval) == -EFAULT);
    ASSERT(retval == -1);
    ASSERT(read_calls == 0);
}

static void test_sys_read_invalid_fd(void)
{
    reset_mocks();

    char buffer[8];

    sys_args_t args = {
        .read = {
            .fd = -1,
            .buf = buffer,
            .len = sizeof(buffer)
        }
    };

    int retval = 0;

    mock_read_result = -EBADF;

    ASSERT(sys_read(&kernel_proc, &args, &retval) == -EBADF);
    ASSERT(retval == -1);
    ASSERT(read_calls == 1);
}

static void test_sys_read_vfs_error(void)
{
    reset_mocks();

    char buffer[8];

    sys_args_t args = {
        .read = {
            .fd = 2,
            .buf = buffer,
            .len = sizeof(buffer)
        }
    };

    int retval = 0;

    mock_read_result = -EIO;

    ASSERT(sys_read(&kernel_proc, &args, &retval) == -EIO);
    ASSERT(retval == -1);
}

static void test_sys_write_success(void)
{
    reset_mocks();

    const char message[] = "Hello Mini-Unix";

    sys_args_t args = {
        .write = {
            .fd = 4,
            .buf = message,
            .len = sizeof(message) - 1
        }
    };

    int retval = -1;

    mock_write_result = sizeof(message) - 1;

    ASSERT(sys_write(&kernel_proc, &args, &retval) == 0);
    ASSERT(retval == (int)sizeof(message) - 1);
    ASSERT(write_calls == 1);
    ASSERT(last_fd == 4);
    ASSERT(last_buffer == message);
    ASSERT(last_count == sizeof(message) - 1);
}

static void test_sys_write_zero_bytes(void)
{
    reset_mocks();

    const char buffer[] = "test";

    sys_args_t args = {
        .write = {
            .fd = 1,
            .buf = buffer,
            .len = 0
        }
    };

    int retval = -1;

    mock_write_result = 0;

    ASSERT(sys_write(&kernel_proc, &args, &retval) == 0);
    ASSERT(retval == 0);
}

static void test_sys_write_null_buffer(void)
{
    reset_mocks();

    sys_args_t args = {
        .write = {
            .fd = 1,
            .buf = NULL,
            .len = 10
        }
    };

    int retval = 0;

    ASSERT(sys_write(&kernel_proc, &args, &retval) == -EFAULT);
    ASSERT(retval == -1);
    ASSERT(write_calls == 0);
}

static void test_sys_write_invalid_fd(void)
{
    reset_mocks();

    const char buffer[] = "test";

    sys_args_t args = {
        .write = {
            .fd = -1,
            .buf = buffer,
            .len = sizeof(buffer)
        }
    };

    int retval = 0;

    mock_write_result = -EBADF;

    ASSERT(sys_write(&kernel_proc, &args, &retval) == -EBADF);
    ASSERT(retval == -1);
}

static void test_sys_write_vfs_error(void)
{
    reset_mocks();

    const char buffer[] = "test";

    sys_args_t args = {
        .write = {
            .fd = 1,
            .buf = buffer,
            .len = sizeof(buffer)
        }
    };

    int retval = 0;

    mock_write_result = -ENOSPC;

    ASSERT(sys_write(&kernel_proc, &args, &retval) == -ENOSPC);
    ASSERT(retval == -1);
}

static void test_sys_open_success(void)
{
    reset_mocks();

    sys_args_t args = {
        .open = {
            .path = "/hello.txt",
            .flags = O_RDWR
        }
    };

    int retval = -1;

    mock_open_result = 5;

    int err = sys_open(&kernel_proc, &args, &retval);

    ASSERT(err == 5);
    ASSERT(retval == 5);
    ASSERT(open_calls == 1);
    ASSERT(strcmp(last_path, "/hello.txt") == 0);
    ASSERT(last_flags == O_RDWR);
}

static void test_sys_open_first_fd(void)
{
    reset_mocks();

    sys_args_t args = {
        .open = {
            .path = "/first.txt",
            .flags = O_RDONLY
        }
    };

    int retval = -1;

    mock_open_result = 0;

    ASSERT(sys_open(&kernel_proc, &args, &retval) == 0);
    ASSERT(retval == 0);
}

static void test_sys_open_null_path(void)
{
    reset_mocks();

    sys_args_t args = {
        .open = {
            .path = NULL,
            .flags = O_RDONLY
        }
    };

    int retval = 0;

    ASSERT(sys_open(&kernel_proc, &args, &retval) == -EFAULT);
    ASSERT(retval == -1);
    ASSERT(open_calls == 0);
}

static void test_sys_open_vfs_error(void)
{
    reset_mocks();

    sys_args_t args = {
        .open = {
            .path = "/missing.txt",
            .flags = O_RDONLY
        }
    };

    int retval = 0;

    mock_open_result = -ENOENT;

    ASSERT(sys_open(&kernel_proc, &args, &retval) == -ENOENT);
    ASSERT(retval == -1);
}

static void test_sys_close_success(void)
{
    reset_mocks();

    sys_args_t args = {
        .close = {
            .fd = 3
        }
    };

    int retval = -1;

    ASSERT(sys_close(&kernel_proc, &args, &retval) == 0);

    ASSERT(retval == 0);
    ASSERT(close_calls == 1);
    ASSERT(last_fd == 3);
}

static void test_sys_close_invalid_fd(void)
{
    reset_mocks();

    sys_args_t args = {
        .close = {
            .fd = -1
        }
    };

    int retval = 0;

    mock_close_result = -EBADF;

    ASSERT(sys_close(&kernel_proc, &args, &retval) == -EBADF);
    ASSERT(retval == -1);
    ASSERT(close_calls == 1);
}

static void test_sys_close_vfs_error(void)
{
    reset_mocks();

    sys_args_t args = {
        .close = {
            .fd = 2
        }
    };

    int retval = 0;

    mock_close_result = -EINVAL;

    ASSERT(sys_close(&kernel_proc, &args, &retval) == -EINVAL);
    ASSERT(retval == -1);
}

static void test_sys_create_success(void)
{
    reset_mocks();

    sys_args_t args = {
        .create = {
            .path = "/new.txt"
        }
    };

    int retval = -1;

    mock_create_result = 0;

    ASSERT(sys_create(&kernel_proc, &args, &retval) == 0);
    ASSERT(retval == 0);
    ASSERT(create_calls == 1);
    ASSERT(strcmp(last_path, "/new.txt") == 0);
}

static void test_sys_create_null_path(void)
{
    reset_mocks();

    sys_args_t args = {
        .create = {
            .path = NULL
        }
    };

    int retval = 0;

    ASSERT(sys_create(&kernel_proc, &args, &retval) == -EFAULT);
    ASSERT(retval == -1);
    ASSERT(create_calls == 0);
}

static void test_sys_create_vfs_error(void)
{
    reset_mocks();

    sys_args_t args = {
        .create = {
            .path = "/existing.txt"
        }
    };

    int retval = 0;

    mock_create_result = -EEXIST;

    ASSERT(sys_create(&kernel_proc, &args, &retval) == -EEXIST);
    ASSERT(retval == -1);
}

static void test_syscalls_dispatch_unknown(void)
{
    reset_mocks();

    struct interrupt_frame frame = {0};

    frame.eax = 100;

    syscall_dispatch(&frame);

    ASSERT(frame.eax == (uint32_t)-1);
}

static void test_syscalls_dispatch_nosys(void)
{
    reset_mocks();

    struct interrupt_frame frame = {0};

    frame.eax = SYS_EXIT;

    syscall_dispatch(&frame);

    ASSERT(frame.eax == (uint32_t)-1);
}

static void test_syscalls_dispatch_fork(void)
{
    reset_mocks();

    struct interrupt_frame frame = {0};

    frame.eax = SYS_FORK;

    syscall_dispatch(&frame);

    ASSERT(frame.eax == (uint32_t)-1);
}

static void test_syscalls_dispatch_close(void)
{
    reset_mocks();

    struct interrupt_frame frame = {0};

    frame.eax = SYS_CLOSE;
    frame.ebx = 7;

    mock_close_result = 0;

    syscall_dispatch(&frame);

    ASSERT(close_calls == 1);
    ASSERT(last_fd == 7);
    ASSERT(frame.eax == 0);
}

static void test_syscalls_dispatch_close_error(void)
{
    reset_mocks();

    struct interrupt_frame frame = {0};

    frame.eax = SYS_CLOSE;
    frame.ebx = 9;

    mock_close_result = -EBADF;

    syscall_dispatch(&frame);

    ASSERT(close_calls == 1);
    ASSERT(last_fd == 9);
    ASSERT(frame.eax == (uint32_t)-EBADF);
}

static void test_syscalls_dispatch_arguments(void)
{
    reset_mocks();

    struct interrupt_frame frame = {0};

    frame.eax = SYS_CLOSE;
    frame.ebx = 11;

    syscall_dispatch(&frame);

    ASSERT(last_fd == 11);
    ASSERT(close_calls == 1);
}

static void test_syscalls_dispatch_invalid_number(void)
{
    reset_mocks();

    struct interrupt_frame frame = {0};

    frame.eax = UINT32_MAX;

    syscall_dispatch(&frame);

    ASSERT(frame.eax == (uint32_t)-1);
}

int main(void)
{
    int failures_before = get_g_assert_failures();

    printf("\n=== SYSCALLS Unit Tests ===\n");

    printf("\n--- INITIALIZATION ---\n");
    test_syscalls_init();

    printf("\n--- READ ---\n");
    test_sys_read_success();
    test_sys_read_zero_bytes();
    test_sys_read_null_buffer();
    test_sys_read_invalid_fd();
    test_sys_read_vfs_error();

    printf("\n--- WRITE ---\n");
    test_sys_write_success();
    test_sys_write_zero_bytes();
    test_sys_write_null_buffer();
    test_sys_write_invalid_fd();
    test_sys_write_vfs_error();

    printf("\n--- OPEN ---\n");
    test_sys_open_success();
    test_sys_open_first_fd();
    test_sys_open_null_path();
    test_sys_open_vfs_error();

    printf("\n--- CLOSE ---\n");
    test_sys_close_success();
    test_sys_close_invalid_fd();
    test_sys_close_vfs_error();

    printf("\n--- CREATE ---\n");
    test_sys_create_success();
    test_sys_create_null_path();
    test_sys_create_vfs_error();

    printf("\n--- SYSCALL DISPATCH ---\n");
    test_syscalls_dispatch_unknown();
    test_syscalls_dispatch_nosys();
    test_syscalls_dispatch_fork();
    test_syscalls_dispatch_close();
    test_syscalls_dispatch_close_error();
    test_syscalls_dispatch_arguments();
    test_syscalls_dispatch_invalid_number();

    int failures_after = get_g_assert_failures();

    if (failures_after == failures_before) {
        printf("\n=== SYSCALLS UNIT TESTS PASSED ===\n");
    } else {
        printf("\n=== SYSCALLS UNIT TESTS FAILED ===\n");
        printf("Failures: %d\n", failures_after - failures_before);
    }

    return failures_after == failures_before ? 0 : 1;
}