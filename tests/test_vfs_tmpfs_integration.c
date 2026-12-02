#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include <fs/vfs.h>
#include <fs/tmpfs.h>
#include <proc/process.h>
#include <lib/assert.h>

#include <fs/file.h>
#include <mm/heap.h>

#include <kernel/errno.h>

void *kmalloc(size_t size)
{
    return malloc(size);
}

void kfree(void *ptr)
{
    free(ptr);
}

void *krealloc(void *ptr, size_t size)
{
    return realloc(ptr, size);
}

int process_alloc_fd(process_t *proc)
{
    if (!proc)
        return -EINVAL;

    for (int i = 0; i < OPEN_MAX; i++) {
        if (!proc->files[i])
            return i;
    }

    return -EMFILE;
}

file_t *process_get_file(process_t *proc, int fd)
{
    if (!proc || fd < 0 || fd >= OPEN_MAX)
        return NULL;

    return proc->files[fd];
}

file_t *file_create(vnode_t *node, uint32_t flags)
{
    file_t *file = kmalloc(sizeof(file_t));

    if (!file)
        return NULL;

    memset(file, 0, sizeof(*file));

    file->node = node;
    file->flags = flags;
    file->refcount = 1;

    return file;
}

void file_destroy(file_t *file)
{
    kfree(file);
}

#define TEST_FILE_PATH "/hello.txt"
#define TEST_FILE_DATA "Hello from Mini Unix!"
#define TEST_FILE_SIZE (sizeof(TEST_FILE_DATA) - 1)

static process_t test_proc;
static vnode_t *test_root;

#define TEST_HEAP_SIZE (1024 * 1024)

static uint64_t test_heap[TEST_HEAP_SIZE / sizeof(uint64_t)];

static void test_setup(void)
{
    memset(&test_proc, 0, sizeof(test_proc));
    test_root = NULL;

    vfs_init();

    ASSERT(tmpfs_init() == 0);
    ASSERT(vfs_mount("/", "tmpfs", NULL) == 0);
    ASSERT(vfs_lookup("/", &test_root) == 0);
    ASSERT(test_root != NULL);
}

/*
 * Initialization and mount
 */

static void test_integration_init(void)
{
    test_setup();

    ASSERT(test_root != NULL);
    ASSERT(test_root->type == VNODE_DIR);
    ASSERT(test_root->ops != NULL);
    ASSERT(test_root->ops->lookup != NULL);
    ASSERT(test_root->ops->create != NULL);
}

/*
 * Create through VFS
 */

static void test_integration_create(void)
{
    test_setup();

    vnode_t *node = NULL;

    ASSERT(vfs_create(
        &test_proc,
        TEST_FILE_PATH,
        &node
    ) == 0);

    ASSERT(node != NULL);

    if (!node)
        return;

    ASSERT(node->type == VNODE_FILE);
    ASSERT(strcmp(node->name, "hello.txt") == 0);

    vnode_t *found = NULL;

    ASSERT(vfs_lookup(TEST_FILE_PATH, &found) == 0);
    ASSERT(found == node);
}

static void test_integration_create_duplicate(void)
{
    test_setup();

    vnode_t *first = NULL;
    vnode_t *second = NULL;

    ASSERT(vfs_create(&test_proc, TEST_FILE_PATH, &first) == 0);

    ASSERT(vfs_create(
        &test_proc,
        TEST_FILE_PATH,
        &second
    ) == -EEXIST);
}

static void test_integration_create_missing_parent(void)
{
    test_setup();

    vnode_t *node = NULL;

    ASSERT(vfs_create(
        &test_proc,
        "/missing/file.txt",
        &node
    ) == -ENOENT);
}

/*
 * Open, write, close, reopen and read
 */

static void test_integration_write_read(void)
{
    test_setup();

    vnode_t *node = NULL;

    ASSERT(vfs_create(
        &test_proc,
        TEST_FILE_PATH,
        &node
    ) == 0);

    int fd = vfs_open(&test_proc, TEST_FILE_PATH, O_RDWR);

    ASSERT(fd >= 0);

    if (fd < 0)
        return;

    ssize_t written = vfs_write(
        &test_proc,
        fd,
        TEST_FILE_DATA,
        TEST_FILE_SIZE
    );

    ASSERT(written == TEST_FILE_SIZE);
    ASSERT(vfs_close(&test_proc, fd) == 0);

    fd = vfs_open(&test_proc, TEST_FILE_PATH, O_RDONLY);

    ASSERT(fd >= 0);

    if (fd < 0)
        return;

    char buffer[64] = {0};

    ssize_t bytes_read = vfs_read(
        &test_proc,
        fd,
        buffer,
        sizeof(buffer)
    );

    ASSERT(bytes_read == TEST_FILE_SIZE);
    ASSERT(memcmp(buffer, TEST_FILE_DATA, TEST_FILE_SIZE) == 0);

    ASSERT(vfs_close(&test_proc, fd) == 0);
}

/*
 * File offsets
 */

static void test_integration_file_offset(void)
{
    test_setup();

    vnode_t *node = NULL;

    ASSERT(vfs_create(
        &test_proc,
        TEST_FILE_PATH,
        &node
    ) == 0);

    int fd = vfs_open(&test_proc, TEST_FILE_PATH, O_RDWR);

    ASSERT(fd >= 0);

    if (fd < 0)
        return;

    ASSERT(vfs_write(&test_proc, fd, "abcdef", 6) == 6);

    char buffer[4] = {0};

    ASSERT(vfs_read(&test_proc, fd, buffer, 3) == 0);

    ASSERT(vfs_close(&test_proc, fd) == 0);

    fd = vfs_open(&test_proc, TEST_FILE_PATH, O_RDONLY);

    ASSERT(fd >= 0);

    if (fd < 0)
        return;

    ASSERT(vfs_read(&test_proc, fd, buffer, 3) == 3);
    ASSERT(memcmp(buffer, "abc", 3) == 0);

    memset(buffer, 0, sizeof(buffer));

    ASSERT(vfs_read(&test_proc, fd, buffer, 3) == 3);
    ASSERT(memcmp(buffer, "def", 3) == 0);

    ASSERT(vfs_close(&test_proc, fd) == 0);
}

/*
 * Multiple descriptors
 */

static void test_integration_multiple_fds(void)
{
    test_setup();

    vnode_t *node = NULL;

    ASSERT(vfs_create(
        &test_proc,
        TEST_FILE_PATH,
        &node
    ) == 0);

    int fd1 = vfs_open(&test_proc, TEST_FILE_PATH, O_RDWR);
    int fd2 = vfs_open(&test_proc, TEST_FILE_PATH, O_RDONLY);

    ASSERT(fd1 >= 0);
    ASSERT(fd2 >= 0);
    ASSERT(fd1 != fd2);

    if (fd1 < 0 || fd2 < 0)
        return;

    ASSERT(vfs_write(&test_proc, fd1, "data", 4) == 4);

    char buffer[8] = {0};

    ASSERT(vfs_read(&test_proc, fd2, buffer, 4) == 4);
    ASSERT(memcmp(buffer, "data", 4) == 0);

    ASSERT(vfs_close(&test_proc, fd1) == 0);
    ASSERT(vfs_close(&test_proc, fd2) == 0);
}

/*
 * Error handling
 */

static void test_integration_open_missing(void)
{
    test_setup();

    ASSERT(vfs_open(
        &test_proc,
        "/missing.txt",
        O_RDONLY
    ) == -ENOENT);
}

static void test_integration_invalid_fd(void)
{
    test_setup();

    char buffer[8];

    ASSERT(vfs_read(&test_proc, -1, buffer, sizeof(buffer)) < 0);
    ASSERT(vfs_write(&test_proc, -1, "x", 1) < 0);
    ASSERT(vfs_close(&test_proc, -1) < 0);
}

static void test_integration_read_only_write(void)
{
    test_setup();

    vnode_t *node = NULL;

    ASSERT(vfs_create(
        &test_proc,
        TEST_FILE_PATH,
        &node
    ) == 0);

    int fd = vfs_open(&test_proc, TEST_FILE_PATH, O_RDONLY);

    ASSERT(fd >= 0);

    if (fd < 0)
        return;

    ASSERT(vfs_write(&test_proc, fd, "x", 1) == -EACCES);

    ASSERT(vfs_close(&test_proc, fd) == 0);
}

/*
 * Unlink
 */

static void test_integration_unlink(void)
{
    test_setup();

    vnode_t *node = NULL;

    ASSERT(vfs_create(
        &test_proc,
        TEST_FILE_PATH,
        &node
    ) == 0);

    int err = tmpfs_unlink(test_root, "hello.txt");
    ASSERT(err == 0);

    vnode_t *found = NULL;

    ASSERT(vfs_lookup(TEST_FILE_PATH, &found) == -ENOENT);
}

static void test_integration_unlink_missing(void)
{
    test_setup();
    
    int err = tmpfs_unlink(test_root, "missing.txt");
    ASSERT(err == -ENOENT);
}

/*
 * Main
 */

int main(void)
{
    int failures_before = get_g_assert_failures();

    printf("\n=== VFS + TMPFS Integration Tests ===\n");

    printf("\n--- INITIALIZATION ---\n");
    test_integration_init();

    printf("\n--- CREATE ---\n");
    test_integration_create();
    test_integration_create_duplicate();
    test_integration_create_missing_parent();

    printf("\n--- READ / WRITE ---\n");
    test_integration_write_read();
    test_integration_file_offset();
    test_integration_multiple_fds();

    printf("\n--- ERRORS ---\n");
    test_integration_open_missing();
    test_integration_invalid_fd();
    test_integration_read_only_write();

    printf("\n--- UNLINK ---\n");
    test_integration_unlink();
    test_integration_unlink_missing();

    int failures_after = get_g_assert_failures();

    if (failures_after == failures_before) {
        printf("\n=== VFS + TMPFS INTEGRATION TESTS PASSED ===\n");
    } else {
        printf("\n=== VFS + TMPFS INTEGRATION TESTS FAILED ===\n");
        printf("Failures: %d\n", failures_after - failures_before);
    }

    return failures_after == failures_before ? 0 : 1;
}