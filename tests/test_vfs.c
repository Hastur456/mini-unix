
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include <fs/vfs.h>
#include <proc/process.h>
#include <lib/assert.h>

#define TEST_NODE_COUNT 16
#define TEST_CONTENT_SIZE 256

static int fail_kmalloc = 0;
static int fail_fs_mount = 0;
static int fail_fs_create = 0;

static vnode_t test_nodes[TEST_NODE_COUNT];
static size_t test_node_count;

static vnode_t *test_root;
static process_t test_proc;

static char test_content[TEST_CONTENT_SIZE];
static size_t test_content_size;

static vnode_ops_t test_dir_ops;
static vnode_ops_t test_file_ops;

void *kmalloc(size_t size)
{
    if (fail_kmalloc)
        return NULL;

    return malloc(size);
}

void kfree(void *ptr)
{
    free(ptr);
}

void process_init(process_t *proc, pid_t pid)
{
    if (!proc)
        return;

    for (int i = 0; i < OPEN_MAX; i++)
        proc->files[i] = NULL;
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

int process_close_fd(process_t *proc, int fd)
{
    if (!proc)
        return -EINVAL;

    if (fd < 0 || fd >= OPEN_MAX)
        return -EINVAL;

    if (!proc->files[fd])
        return -EBADF;

    proc->files[fd] = NULL;
    return 0;
}

file_t *file_create(vnode_t *node, uint32_t flags)
{
    file_t *file = kmalloc(sizeof(file_t));

    if (!file)
        return NULL;

    file->node = node;
    file->offset = 0;
    file->flags = flags;
    file->refcount = 1;

    return file;
}

void file_destroy(file_t *file)
{
    kfree(file);
}

static vnode_t *test_new_node(
    const char *name,
    vnode_type_t type,
    vnode_t *parent,
    vnode_ops_t *ops)
{
    if (test_node_count >= TEST_NODE_COUNT)
        return NULL;

    vnode_t *node = &test_nodes[test_node_count++];

    memset(node, 0, sizeof(*node));

    strncpy(node->name, name, VFS_MAX_NAME);
    node->type = type;
    node->inode = (uint32_t)test_node_count;
    node->refcount = 1;
    node->parent = parent;
    node->ops = ops;

    return node;
}

static int test_lookup(
    vnode_t *dir,
    const char *name,
    vnode_t **result)
{
    if (!dir || !name || !result)
        return -EINVAL;

    for (size_t i = 0; i < test_node_count; i++) {
        vnode_t *node = &test_nodes[i];

        if (node->parent == dir &&
            strcmp(node->name, name) == 0) {
            *result = node;
            return 0;
        }
    }

    return -ENOENT;
}

static int test_create(
    vnode_t *dir,
    const char *name,
    vnode_t **result)
{
    if (!dir || !name || !result)
        return -EINVAL;

    if (fail_fs_create)
        return -EIO;

    vnode_t *existing = NULL;

    if (test_lookup(dir, name, &existing) == 0)
        return -EEXIST;

    vnode_t *node = test_new_node(
        name,
        VNODE_FILE,
        dir,
        &test_file_ops
    );

    if (!node)
        return -ENOMEM;

    *result = node;
    return 0;
}

static ssize_t test_read(
    vnode_t *node,
    size_t offset,
    void *buffer,
    size_t size)
{
    (void)node;

    if (!buffer)
        return -EFAULT;

    if (offset >= test_content_size)
        return 0;

    size_t available = test_content_size - offset;

    if (size > available)
        size = available;

    memcpy(buffer, test_content + offset, size);

    return (ssize_t)size;
}

static ssize_t test_write(
    vnode_t *node,
    size_t offset,
    const void *buffer,
    size_t size)
{
    (void)node;

    if (!buffer)
        return -EFAULT;

    if (offset >= TEST_CONTENT_SIZE)
        return -ENOSPC;

    size_t available = TEST_CONTENT_SIZE - offset;

    if (size > available)
        size = available;

    memcpy(test_content + offset, buffer, size);

    if (offset + size > test_content_size)
        test_content_size = offset + size;

    return (ssize_t)size;
}

static vnode_t *test_mount_root;

static int test_fs_mount(void *device, vnode_t **root)
{
    (void)device;

    if (fail_fs_mount)
        return -EIO;

    if (!root || !test_mount_root)
        return -EINVAL;

    *root = test_mount_root;

    return 0;
}

static filesystem_t test_fs = {
    .name = "testfs",
    .mount = test_fs_mount
};

static void test_reset(void)
{
    fail_kmalloc = 0;
    fail_fs_mount = 0;
    fail_fs_create = 0;

    test_node_count = 0;
    test_content_size = 0;

    memset(test_nodes, 0, sizeof(test_nodes));
    memset(test_content, 0, sizeof(test_content));

    memset(&test_dir_ops, 0, sizeof(test_dir_ops));
    memset(&test_file_ops, 0, sizeof(test_file_ops));

    test_dir_ops.lookup = test_lookup;
    test_dir_ops.create = test_create;

    test_file_ops.read = test_read;
    test_file_ops.write = test_write;

    vfs_init();
    process_init(&test_proc, 0);

    test_root = test_new_node(
        "/",
        VNODE_DIR,
        NULL,
        &test_dir_ops
    );

    test_mount_root = test_root;

    ASSERT(test_root != NULL);

    ASSERT(vfs_register_fs(&test_fs) == 0);
    ASSERT(vfs_mount("/", "testfs", NULL) == 0);
}

static vnode_t *test_add_file(const char *name)
{
    vnode_t *node = NULL;

    if (test_create(test_root, name, &node) < 0)
        return NULL;

    return node;
}

static vnode_t *test_add_dir(const char *name)
{
    return test_new_node(
        name,
        VNODE_DIR,
        test_root,
        &test_dir_ops
    );
}

static void test_vnode_alloc(void)
{
    test_reset();

    vnode_t *node = vnode_alloc();

    ASSERT(node != NULL);

    if (!node)
        return;

    ASSERT(node->type == VNODE_DIR);
    ASSERT(node->ops == NULL);
    ASSERT(node->inode == 0);
    ASSERT(node->refcount == 1);
    ASSERT(node->private_data == NULL);
    ASSERT(node->mounted_here == NULL);
    ASSERT(node->parent == NULL);

    kfree(node);

    fail_kmalloc = 1;
    ASSERT(vnode_alloc() == NULL);
    fail_kmalloc = 0;
}

static void test_vfs_init(void)
{
    vfs_init();

    ASSERT(vfs_find_fs("testfs") == NULL);

    ASSERT(vfs_register_fs(&test_fs) == 0);
    ASSERT(vfs_find_fs("testfs") == &test_fs);
}

static void test_vfs_register_fs(void)
{
    test_reset();

    filesystem_t fs = {
        .name = "anotherfs",
        .mount = test_fs_mount
    };

    ASSERT(vfs_register_fs(&fs) == 0);
    ASSERT(vfs_find_fs("anotherfs") == &fs);
}

static void test_vfs_register_invalid_fs(void)
{
    test_reset();

    ASSERT(vfs_register_fs(NULL) == -EINVAL);

    filesystem_t no_name = {
        .name = NULL,
        .mount = test_fs_mount
    };

    filesystem_t no_mount = {
        .name = "invalid",
        .mount = NULL
    };

    ASSERT(vfs_register_fs(&no_name) == -EINVAL);
    ASSERT(vfs_register_fs(&no_mount) == -EINVAL);
}

static void test_vfs_register_duplicate_fs(void)
{
    test_reset();

    ASSERT(vfs_register_fs(&test_fs) == -EEXIST);
}

static void test_vfs_register_fs_limit(void)
{
    test_reset();

    filesystem_t filesystems[MAX_FILESYSTEMS];

    for (int i = 0; i < MAX_FILESYSTEMS - 1; i++) {
        char *name = malloc(16);

        ASSERT(name != NULL);

        if (!name)
            return;

        snprintf(name, 16, "fs%d", i);

        filesystems[i].name = name;
        filesystems[i].mount = test_fs_mount;

        ASSERT(vfs_register_fs(&filesystems[i]) == 0);
    }

    filesystem_t extra = {
        .name = "extra",
        .mount = test_fs_mount
    };

    ASSERT(vfs_register_fs(&extra) == -ENOSPC);

    for (int i = 0; i < MAX_FILESYSTEMS - 1; i++)
        free((void *)filesystems[i].name);
}

static void test_vfs_find_fs(void)
{
    test_reset();

    ASSERT(vfs_find_fs("testfs") == &test_fs);
    ASSERT(vfs_find_fs("missing") == NULL);
    ASSERT(vfs_find_fs(NULL) == NULL);
}

static void test_vfs_lookup_root(void)
{
    test_reset();

    vnode_t *result = NULL;

    ASSERT(vfs_lookup("/", &result) == 0);
    ASSERT(result == test_root);
}

static void test_vfs_lookup_existing(void)
{
    test_reset();

    vnode_t *file = test_add_file("hello.txt");
    vnode_t *result = NULL;

    ASSERT(file != NULL);
    ASSERT(vfs_lookup("/hello.txt", &result) == 0);
    ASSERT(result == file);
}

static void test_vfs_lookup_missing(void)
{
    test_reset();

    vnode_t *result = NULL;

    ASSERT(vfs_lookup("/missing.txt", &result) == -ENOENT);
}

static void test_vfs_lookup_invalid_path(void)
{
    test_reset();

    vnode_t *result = NULL;

    ASSERT(vfs_lookup(NULL, &result) == -EINVAL);
    ASSERT(vfs_lookup("relative", &result) == -EINVAL);
    ASSERT(vfs_lookup("/", NULL) == -EINVAL);
}

static void test_vfs_lookup_nested(void)
{
    test_reset();

    vnode_t *dir = test_add_dir("home");
    ASSERT(dir != NULL);

    vnode_t *file = test_new_node(
        "data.txt",
        VNODE_FILE,
        dir,
        &test_file_ops
    );

    ASSERT(file != NULL);

    vnode_t *result = NULL;

    ASSERT(vfs_lookup("/home/data.txt", &result) == 0);
    ASSERT(result == file);
}

static void test_vfs_mount_success(void)
{
    test_reset();

    vnode_t *dir = test_add_dir("mnt");
    ASSERT(dir != NULL);

    ASSERT(vfs_mount("/mnt", "testfs", NULL) == 0);
    ASSERT(dir->mounted_here != NULL);
    ASSERT(dir->mounted_here->root == test_mount_root);
    ASSERT(test_mount_root->parent == dir);
}

static void test_vfs_mount_unknown_fs(void)
{
    test_reset();

    ASSERT(vfs_mount("/", "unknown", NULL) == -ENODEV);
}

static void test_vfs_mount_invalid_path(void)
{
    test_reset();

    ASSERT(vfs_mount("/missing", "testfs", NULL) == -ENOENT);
}

static void test_vfs_mount_failure(void)
{
    test_reset();

    fail_fs_mount = 1;

    ASSERT(vfs_mount("/", "testfs", NULL) == -EIO);

    fail_fs_mount = 0;
}

static void test_vfs_mount_allocation_failure(void)
{
    test_reset();

    vnode_t *dir = test_add_dir("mnt");
    ASSERT(dir != NULL);

    fail_kmalloc = 1;

    ASSERT(vfs_mount("/mnt", "testfs", NULL) == -ENOMEM);
    ASSERT(dir->mounted_here == NULL);

    fail_kmalloc = 0;
}

static void test_vfs_create_success(void)
{
    test_reset();

    vnode_t *result = NULL;

    ASSERT(vfs_create(&test_proc, "/new.txt", &result) == 0);
    ASSERT(result != NULL);
    ASSERT(strcmp(result->name, "new.txt") == 0);
}

static void test_vfs_create_duplicate(void)
{
    test_reset();

    vnode_t *first = NULL;
    vnode_t *second = NULL;

    ASSERT(vfs_create(&test_proc, "/file.txt", &first) == 0);
    ASSERT(vfs_create(&test_proc, "/file.txt", &second) == -EEXIST);
}

static void test_vfs_create_missing_parent(void)
{
    test_reset();

    vnode_t *result = NULL;

    ASSERT(vfs_create(
        &test_proc,
        "/missing/file.txt",
        &result
    ) == -ENOENT);
}

static void test_vfs_create_invalid_path(void)
{
    test_reset();

    vnode_t *result = NULL;

    ASSERT(vfs_create(&test_proc, "/", &result) == -EEXIST);
    ASSERT(vfs_create(&test_proc, NULL, &result) == -EINVAL);
    ASSERT(vfs_create(&test_proc, "relative", &result) == -EINVAL);
    ASSERT(vfs_create(&test_proc, "/file", NULL) == -EINVAL);
}

static void test_vfs_create_failure(void)
{
    test_reset();

    vnode_t *result = NULL;

    fail_fs_create = 1;

    ASSERT(vfs_create(&test_proc, "/file.txt", &result) == -EIO);

    fail_fs_create = 0;
}

static void test_vfs_create_missing_operation(void)
{
    test_reset();

    vnode_ops_t lookup_only = {
        .lookup = test_lookup
    };

    test_root->ops = &lookup_only;

    vnode_t *result = NULL;

    ASSERT(vfs_create(&test_proc, "/file.txt", &result) == -ENOSYS);
}

static void test_vfs_open_success(void)
{
    test_reset();

    vnode_t *node = test_add_file("open.txt");
    ASSERT(node != NULL);

    int fd = vfs_open(&test_proc, "/open.txt", O_RDWR);

    ASSERT(fd == 0);
    ASSERT(process_get_file(&test_proc, fd) != NULL);
    ASSERT(process_get_file(&test_proc, fd)->node == node);
}

static void test_vfs_open_invalid_path(void)
{
    test_reset();

    ASSERT(vfs_open(&test_proc, "/missing", O_RDONLY) == -ENOENT);
}

static void test_vfs_open_no_free_fd(void)
{
    test_reset();

    vnode_t *node = test_add_file("full.txt");
    ASSERT(node != NULL);

    for (int i = 0; i < OPEN_MAX; i++) {
        test_proc.files[i] = file_create(node, O_RDONLY);
        ASSERT(test_proc.files[i] != NULL);
    }

    ASSERT(vfs_open(&test_proc, "/full.txt", O_RDONLY) == -EMFILE);

    for (int i = 0; i < OPEN_MAX; i++) {
        file_destroy(test_proc.files[i]);
        test_proc.files[i] = NULL;
    }
}

static void test_vfs_open_allocation_failure(void)
{
    test_reset();

    test_add_file("memory.txt");

    fail_kmalloc = 1;

    ASSERT(vfs_open(&test_proc, "/memory.txt", O_RDONLY) == -ENOMEM);
    ASSERT(test_proc.files[0] == NULL);

    fail_kmalloc = 0;
}

static void test_vfs_close_success(void)
{
    test_reset();

    test_add_file("close.txt");

    int fd = vfs_open(&test_proc, "/close.txt", O_RDONLY);

    ASSERT(fd >= 0);
    ASSERT(vfs_close(&test_proc, fd) == 0);
    ASSERT(test_proc.files[fd] == NULL);
}

static void test_vfs_close_invalid_fd(void)
{
    test_reset();

    ASSERT(vfs_close(&test_proc, -1) == -EBADF);
    ASSERT(vfs_close(&test_proc, OPEN_MAX) == -EBADF);
}

static void test_vfs_close_empty_fd(void)
{
    test_reset();

    ASSERT(vfs_close(&test_proc, 0) == -ENOENT);
}

static void test_vfs_close_null_process(void)
{
    ASSERT(vfs_close(NULL, 0) == -EINVAL);
}

static void test_vfs_read_success(void)
{
    test_reset();

    test_add_file("read.txt");

    memcpy(test_content, "hello", 5);
    test_content_size = 5;

    int fd = vfs_open(&test_proc, "/read.txt", O_RDONLY);

    char buffer[16] = {0};

    ASSERT(vfs_read(&test_proc, fd, buffer, 5) == 5);
    ASSERT(memcmp(buffer, "hello", 5) == 0);
    ASSERT(test_proc.files[fd]->offset == 5);

    vfs_close(&test_proc, fd);
}

static void test_vfs_read_zero_count(void)
{
    test_reset();

    ASSERT(vfs_read(&test_proc, 0, NULL, 0) == 0);
}

static void test_vfs_read_invalid_fd(void)
{
    test_reset();

    char buffer[8];

    ASSERT(vfs_read(&test_proc, -1, buffer, sizeof(buffer)) == -EBADF);
    ASSERT(vfs_read(&test_proc, OPEN_MAX, buffer, sizeof(buffer)) == -EBADF);
}

static void test_vfs_read_invalid_buffer(void)
{
    test_reset();

    ASSERT(vfs_read(&test_proc, 0, NULL, 10) == -EFAULT);
}

static void test_vfs_read_access_denied(void)
{
    test_reset();

    test_add_file("write-only.txt");

    int fd = vfs_open(&test_proc, "/write-only.txt", O_WRONLY);

    char buffer[8];

    ASSERT(vfs_read(&test_proc, fd, buffer, sizeof(buffer)) == -EACCES);

    vfs_close(&test_proc, fd);
}

static void test_vfs_read_missing_operation(void)
{
    test_reset();

    vnode_ops_t ops = {
        .write = test_write
    };

    test_file_ops = ops;

    test_add_file("no-read.txt");

    int fd = vfs_open(&test_proc, "/no-read.txt", O_RDONLY);

    char buffer[8];

    ASSERT(vfs_read(&test_proc, fd, buffer, sizeof(buffer)) == -ENOSYS);

    vfs_close(&test_proc, fd);
}

static void test_vfs_read_null_process(void)
{
    char buffer[8];

    ASSERT(vfs_read(NULL, 0, buffer, sizeof(buffer)) == -EINVAL);
}

static void test_vfs_read_eof(void)
{
    test_reset();

    test_add_file("eof.txt");

    int fd = vfs_open(&test_proc, "/eof.txt", O_RDONLY);

    char buffer[8];

    ASSERT(vfs_read(&test_proc, fd, buffer, sizeof(buffer)) == 0);

    vfs_close(&test_proc, fd);
}

static void test_vfs_read_callback_error(void)
{
    test_reset();

    ssize_t (*original_read)(vnode_t *, size_t, void *, size_t) =
        test_file_ops.read;

    test_file_ops.read = NULL;

    test_add_file("error.txt");

    int fd = vfs_open(&test_proc, "/error.txt", O_RDONLY);

    char buffer[8];

    ASSERT(vfs_read(&test_proc, fd, buffer, sizeof(buffer)) == -ENOSYS);

    vfs_close(&test_proc, fd);

    test_file_ops.read = original_read;
}

static void test_vfs_write_success(void)
{
    test_reset();

    test_add_file("write.txt");

    int fd = vfs_open(&test_proc, "/write.txt", O_WRONLY);

    ASSERT(vfs_write(&test_proc, fd, "hello", 5) == 5);
    ASSERT(test_proc.files[fd]->offset == 5);
    ASSERT(test_content_size == 5);
    ASSERT(memcmp(test_content, "hello", 5) == 0);

    vfs_close(&test_proc, fd);
}

static void test_vfs_write_zero_count(void)
{
    test_reset();

    ASSERT(vfs_write(&test_proc, 0, NULL, 0) == 0);
}

static void test_vfs_write_invalid_fd(void)
{
    test_reset();

    ASSERT(vfs_write(&test_proc, -1, "x", 1) == -EBADF);
    ASSERT(vfs_write(&test_proc, OPEN_MAX, "x", 1) == -EBADF);
}

static void test_vfs_write_invalid_buffer(void)
{
    test_reset();

    ASSERT(vfs_write(&test_proc, 0, NULL, 10) == -EINVAL);
}

static void test_vfs_write_access_denied(void)
{
    test_reset();

    test_add_file("read-only.txt");

    int fd = vfs_open(&test_proc, "/read-only.txt", O_RDONLY);

    ASSERT(vfs_write(&test_proc, fd, "x", 1) == -EACCES);

    vfs_close(&test_proc, fd);
}

static void test_vfs_write_missing_operation(void)
{
    test_reset();

    vnode_ops_t ops = {
        .read = test_read
    };

    test_file_ops = ops;

    test_add_file("no-write.txt");

    int fd = vfs_open(&test_proc, "/no-write.txt", O_WRONLY);

    ASSERT(vfs_write(&test_proc, fd, "x", 1) == -ENOSYS);

    vfs_close(&test_proc, fd);
}

static void test_vfs_write_null_process(void)
{
    ASSERT(vfs_write(NULL, 0, "x", 1) == -EINVAL);
}

static void test_vfs_write_callback_error(void)
{
    test_reset();

    test_file_ops.write = NULL;

    test_add_file("write-error.txt");

    int fd = vfs_open(&test_proc, "/write-error.txt", O_WRONLY);

    ASSERT(vfs_write(&test_proc, fd, "x", 1) == -ENOSYS);

    vfs_close(&test_proc, fd);
}

static void test_vfs_read_write_offset(void)
{
    test_reset();

    test_add_file("rw.txt");

    int fd = vfs_open(&test_proc, "/rw.txt", O_RDWR);

    ASSERT(vfs_write(&test_proc, fd, "hello", 5) == 5);

    char buffer[8] = {0};

    ASSERT(vfs_read(&test_proc, fd, buffer, 5) == 0);

    ASSERT(test_proc.files[fd]->offset == 5);

    test_proc.files[fd]->offset = 0;

    ASSERT(vfs_read(&test_proc, fd, buffer, 5) == 5);
    ASSERT(memcmp(buffer, "hello", 5) == 0);

    vfs_close(&test_proc, fd);
}

static void test_vfs_close_reference_count(void)
{
    test_reset();

    test_add_file("ref.txt");

    int fd = vfs_open(&test_proc, "/ref.txt", O_RDONLY);

    ASSERT(fd >= 0);
    ASSERT(test_proc.files[fd]->refcount == 1);

    ASSERT(vfs_close(&test_proc, fd) == 0);
    ASSERT(test_proc.files[fd] == NULL);
}


int main(void)
{
    int failures_before = get_g_assert_failures();

    printf("\n=== VFS Unit Tests ===\n");

    printf("\n--- VNODE ---\n");
    test_vnode_alloc();

    printf("\n--- INITIALIZATION ---\n");
    test_vfs_init();

    printf("\n--- FILESYSTEM REGISTRATION ---\n");
    test_vfs_register_fs();
    test_vfs_register_invalid_fs();
    test_vfs_register_duplicate_fs();
    test_vfs_register_fs_limit();
    test_vfs_find_fs();

    printf("\n--- LOOKUP ---\n");
    test_vfs_lookup_root();
    test_vfs_lookup_existing();
    test_vfs_lookup_missing();
    test_vfs_lookup_invalid_path();
    test_vfs_lookup_nested();

    printf("\n--- MOUNT ---\n");
    test_vfs_mount_success();
    test_vfs_mount_unknown_fs();
    test_vfs_mount_invalid_path();
    test_vfs_mount_failure();
    test_vfs_mount_allocation_failure();

    printf("\n--- CREATE ---\n");
    test_vfs_create_success();
    test_vfs_create_duplicate();
    test_vfs_create_missing_parent();
    test_vfs_create_invalid_path();
    test_vfs_create_failure();
    test_vfs_create_missing_operation();

    printf("\n--- OPEN ---\n");
    test_vfs_open_success();
    test_vfs_open_invalid_path();
    test_vfs_open_no_free_fd();
    test_vfs_open_allocation_failure();

    printf("\n--- CLOSE ---\n");
    test_vfs_close_success();
    test_vfs_close_invalid_fd();
    test_vfs_close_empty_fd();
    test_vfs_close_null_process();
    test_vfs_close_reference_count();

    printf("\n--- READ ---\n");
    test_vfs_read_success();
    test_vfs_read_zero_count();
    test_vfs_read_invalid_fd();
    test_vfs_read_invalid_buffer();
    test_vfs_read_access_denied();
    test_vfs_read_missing_operation();
    test_vfs_read_null_process();
    test_vfs_read_eof();
    test_vfs_read_callback_error();

    printf("\n--- WRITE ---\n");
    test_vfs_write_success();
    test_vfs_write_zero_count();
    test_vfs_write_invalid_fd();
    test_vfs_write_invalid_buffer();
    test_vfs_write_access_denied();
    test_vfs_write_missing_operation();
    test_vfs_write_null_process();
    test_vfs_write_callback_error();

    printf("\n--- FILE OFFSET ---\n");
    test_vfs_read_write_offset();

    int failures_after = get_g_assert_failures();

    if (failures_after == failures_before) {
        printf("\n=== VFS UNIT TESTS PASSED ===\n");
    } else {
        printf("\n=== VFS UNIT TESTS FAILED ===\n");
        printf("Failures: %d\n", failures_after - failures_before);
    }

    return failures_after == failures_before ? 0 : 1;
}