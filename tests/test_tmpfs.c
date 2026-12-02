
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include <fs/tmpfs.h>
#include <lib/assert.h>

#define TEST_CONTENT_SIZE 256

static int fail_kmalloc_after = -1;
static int fail_krealloc = 0;
static int register_result = 0;

static filesystem_t *registered_fs = NULL;
static vnode_t *test_root = NULL;

static int allocation_count = 0;

void *kmalloc(size_t size)
{
    if (fail_kmalloc_after == 0)
        return NULL;

    if (fail_kmalloc_after > 0)
        fail_kmalloc_after--;

    void *ptr = malloc(size);

    if (ptr)
        allocation_count++;

    return ptr;
}

void kfree(void *ptr)
{
    if (ptr) {
        allocation_count--;
        free(ptr);
    }
}

void *krealloc(void *ptr, size_t size)
{
    if (fail_krealloc)
        return NULL;

    void *new_ptr = realloc(ptr, size);

    if (new_ptr && !ptr)
        allocation_count++;

    return new_ptr;
}

vnode_t *vnode_alloc(void)
{
    vnode_t *node = kmalloc(sizeof(vnode_t));

    if (!node)
        return NULL;

    memset(node, 0, sizeof(vnode_t));

    node->type = VNODE_DIR;
    node->refcount = 1;

    return node;
}

int vfs_register_fs(filesystem_t *fs)
{
    if (!fs)
        return -EINVAL;

    if (register_result < 0)
        return register_result;

    registered_fs = fs;

    return 0;
}

static void test_destroy_tree(vnode_t *node)
{
    if (!node)
        return;

    tmpfs_inode_t *inode = node->private_data;

    if (!inode)
        return;

    tmpfs_inode_t *child = inode->first_child;

    while (child) {
        tmpfs_inode_t *next = child->next_sibling;

        test_destroy_tree(child->vnode);

        child = next;
    }

    if (inode->data)
        kfree(inode->data);

    kfree(node);
    kfree(inode);
}

static void test_reset(void)
{
    if (test_root) {
        test_destroy_tree(test_root);
        test_root = NULL;
    }

    fail_kmalloc_after = -1;
    fail_krealloc = 0;
    register_result = 0;

    registered_fs = NULL;
}

static int test_setup(void)
{
    test_reset();

    int result = tmpfs_mount(NULL, &test_root);

    ASSERT(result == 0);
    ASSERT(test_root != NULL);

    return result;
}

static vnode_t *test_create_file(
    vnode_t *dir,
    const char *name)
{
    vnode_t *result = NULL;

    int err = tmpfs_create(dir, name, &result);

    if (err < 0)
        return NULL;

    return result;
}

static vnode_t *test_create_directory(
    vnode_t *parent,
    const char *name)
{
    if (!parent || !parent->private_data)
        return NULL;

    tmpfs_inode_t *parent_inode = parent->private_data;

    tmpfs_inode_t *inode = kmalloc(sizeof(tmpfs_inode_t));

    if (!inode)
        return NULL;

    memset(inode, 0, sizeof(*inode));

    inode->type = TMPFS_TYPE_DIR;
    inode->parent = parent_inode;

    strncpy(inode->name, name, TMPFS_MAX_NAME - 1);

    vnode_t *node = vnode_alloc();

    if (!node) {
        kfree(inode);
        return NULL;
    }

    node->type = VNODE_DIR;
    node->private_data = inode;
    node->ops = parent->ops;

    strncpy(node->name, name, VFS_MAX_NAME);

    inode->vnode = node;

    inode->next_sibling = parent_inode->first_child;
    parent_inode->first_child = inode;

    return node;
}

static void test_tmpfs_init(void)
{
    test_reset();

    ASSERT(tmpfs_init() == 0);
    ASSERT(registered_fs != NULL);
    ASSERT(strcmp(registered_fs->name, "tmpfs") == 0);
    ASSERT(registered_fs->mount == tmpfs_mount);
}

static void test_tmpfs_init_failure(void)
{
    test_reset();

    register_result = -ENOSPC;

    ASSERT(tmpfs_init() == -ENOSPC);
}

static void test_tmpfs_mount_success(void)
{
    test_reset();

    vnode_t *root = NULL;

    ASSERT(tmpfs_mount(NULL, &root) == 0);
    ASSERT(root != NULL);

    if (!root)
        return;

    ASSERT(root->type == VNODE_DIR);
    ASSERT(strcmp(root->name, "/") == 0);
    ASSERT(root->parent == root);
    ASSERT(root->private_data != NULL);

    tmpfs_inode_t *inode = root->private_data;

    ASSERT(inode->type == TMPFS_TYPE_DIR);
    ASSERT(inode->parent == NULL);
    ASSERT(inode->vnode == root);

    test_root = root;
}

static void test_tmpfs_mount_null(void)
{
    test_reset();

    ASSERT(tmpfs_mount(NULL, NULL) == -EINVAL);
}

static void test_tmpfs_mount_inode_allocation_failure(void)
{
    test_reset();

    vnode_t *root = NULL;

    fail_kmalloc_after = 0;

    ASSERT(tmpfs_mount(NULL, &root) == -ENOMEM);
    ASSERT(root == NULL);
}

static void test_tmpfs_mount_vnode_allocation_failure(void)
{
    test_reset();

    vnode_t *root = NULL;

    fail_kmalloc_after = 1;

    ASSERT(tmpfs_mount(NULL, &root) == -ENOMEM);
    ASSERT(root == NULL);
    ASSERT(allocation_count == 0);
}

static void test_tmpfs_lookup_root(void)
{
    test_setup();

    vnode_t *result = NULL;

    ASSERT(tmpfs_lookup(test_root, ".", &result) == 0);
    ASSERT(result == test_root);
}

static void test_tmpfs_lookup_parent(void)
{
    test_setup();

    vnode_t *result = NULL;

    ASSERT(tmpfs_lookup(test_root, "..", &result) == 0);
    ASSERT(result == test_root);
}

static void test_tmpfs_lookup_existing(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "hello.txt");

    ASSERT(file != NULL);

    vnode_t *result = NULL;

    ASSERT(tmpfs_lookup(test_root, "hello.txt", &result) == 0);
    ASSERT(result == file);
}

static void test_tmpfs_lookup_missing(void)
{
    test_setup();

    vnode_t *result = NULL;

    ASSERT(tmpfs_lookup(test_root, "missing.txt", &result) == -ENOENT);
}

static void test_tmpfs_lookup_invalid(void)
{
    test_setup();

    vnode_t *result = NULL;

    ASSERT(tmpfs_lookup(NULL, "file", &result) == -EINVAL);
    ASSERT(tmpfs_lookup(test_root, NULL, &result) == -EINVAL);
    ASSERT(tmpfs_lookup(test_root, "file", NULL) == -EINVAL);
}

static void test_tmpfs_lookup_invalid_inode(void)
{
    test_setup();

    vnode_t invalid = {0};
    vnode_t *result = NULL;

    ASSERT(tmpfs_lookup(&invalid, "file", &result) == -EINVAL);
}

static void test_tmpfs_lookup_nested(void)
{
    test_setup();

    vnode_t *dir = test_create_directory(test_root, "home");

    ASSERT(dir != NULL);

    vnode_t *file = test_create_file(dir, "data.txt");

    ASSERT(file != NULL);

    vnode_t *result = NULL;

    ASSERT(tmpfs_lookup(dir, "data.txt", &result) == 0);
    ASSERT(result == file);

    ASSERT(tmpfs_lookup(dir, "..", &result) == 0);
    ASSERT(result == test_root);
}

static void test_tmpfs_create_success(void)
{
    test_setup();

    vnode_t *file = NULL;

    ASSERT(tmpfs_create(test_root, "file.txt", &file) == 0);
    ASSERT(file != NULL);

    if (!file)
        return;

    ASSERT(file->type == VNODE_FILE);
    ASSERT(strcmp(file->name, "file.txt") == 0);
    ASSERT(file->private_data != NULL);

    tmpfs_inode_t *inode = file->private_data;

    ASSERT(inode->type == TMPFS_TYPE_FILE);
    ASSERT(inode->parent == test_root->private_data);
    ASSERT(inode->vnode == file);

    ASSERT(((tmpfs_inode_t *)test_root->private_data)->first_child == inode);
}

static void test_tmpfs_create_duplicate(void)
{
    test_setup();

    vnode_t *first = NULL;
    vnode_t *second = NULL;

    ASSERT(tmpfs_create(test_root, "file.txt", &first) == 0);
    ASSERT(tmpfs_create(test_root, "file.txt", &second) == -EEXIST);
}

static void test_tmpfs_create_invalid(void)
{
    test_setup();

    vnode_t *result = NULL;

    ASSERT(tmpfs_create(NULL, "file", &result) == -EINVAL);
    ASSERT(tmpfs_create(test_root, NULL, &result) == -EINVAL);
    ASSERT(tmpfs_create(test_root, "file", NULL) == -EINVAL);
}

static void test_tmpfs_create_non_directory(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "file.txt");

    ASSERT(file != NULL);

    vnode_t *result = NULL;

    ASSERT(tmpfs_create(file, "nested.txt", &result) == -EINVAL);
}

static void test_tmpfs_create_invalid_inode(void)
{
    test_setup();

    vnode_t invalid = {0};
    vnode_t *result = NULL;

    ASSERT(tmpfs_create(&invalid, "file", &result) == -EINVAL);
}

static void test_tmpfs_create_inode_allocation_failure(void)
{
    test_setup();

    vnode_t *result = NULL;

    fail_kmalloc_after = 0;

    ASSERT(tmpfs_create(test_root, "file.txt", &result) == -ENOMEM);

    tmpfs_inode_t *root_inode = test_root->private_data;

    ASSERT(root_inode->first_child == NULL);
}

static void test_tmpfs_create_vnode_allocation_failure(void)
{
    test_setup();

    vnode_t *result = NULL;

    fail_kmalloc_after = 1;

    ASSERT(tmpfs_create(test_root, "file.txt", &result) == -ENOMEM);

    tmpfs_inode_t *root_inode = test_root->private_data;

    ASSERT(root_inode->first_child == NULL);
    ASSERT(allocation_count == 2);

    fail_kmalloc_after = -1;
}

static void test_tmpfs_read_success(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "read.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_write(file, 0, "hello", 5) == 5);

    char buffer[16] = {0};

    ASSERT(tmpfs_read(file, 0, buffer, 5) == 5);
    ASSERT(memcmp(buffer, "hello", 5) == 0);
}

static void test_tmpfs_read_partial(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "partial.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_write(file, 0, "hello", 5) == 5);

    char buffer[16] = {0};

    ASSERT(tmpfs_read(file, 2, buffer, 3) == 3);
    ASSERT(memcmp(buffer, "llo", 3) == 0);
}

static void test_tmpfs_read_eof(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "eof.txt");

    ASSERT(file != NULL);

    char buffer[8];

    ASSERT(tmpfs_read(file, 0, buffer, sizeof(buffer)) == 0);
}

static void test_tmpfs_read_zero_count(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "zero.txt");

    ASSERT(file != NULL);

    char buffer[8];

    ASSERT(tmpfs_read(file, 0, buffer, 0) == 0);
}

static void test_tmpfs_read_invalid(void)
{
    test_setup();

    char buffer[8];

    ASSERT(tmpfs_read(NULL, 0, buffer, sizeof(buffer)) == -EINVAL);
    ASSERT(tmpfs_read(test_root, 0, buffer, sizeof(buffer)) == -EINVAL);
    ASSERT(tmpfs_read(test_root, 0, NULL, sizeof(buffer)) == -EINVAL);
}

static void test_tmpfs_read_directory(void)
{
    test_setup();

    char buffer[8];

    ASSERT(tmpfs_read(test_root, 0, buffer, sizeof(buffer)) == -EINVAL);
}

static void test_tmpfs_write_success(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "write.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_write(file, 0, "hello", 5) == 5);

    tmpfs_inode_t *inode = file->private_data;

    ASSERT(inode->size == 5);
    ASSERT(memcmp(inode->data, "hello", 5) == 0);
}

static void test_tmpfs_write_overwrite(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "overwrite.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_write(file, 0, "hello", 5) == 5);
    ASSERT(tmpfs_write(file, 1, "ABC", 3) == 3);

    tmpfs_inode_t *inode = file->private_data;

    ASSERT(inode->size == 5);
    ASSERT(memcmp(inode->data, "hABC o", 5) != 0);
    ASSERT(memcmp(inode->data, "hABCo", 5) == 0);
}

static void test_tmpfs_write_extend(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "extend.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_write(file, 0, "hello", 5) == 5);
    ASSERT(tmpfs_write(file, 5, " world", 6) == 6);

    tmpfs_inode_t *inode = file->private_data;

    ASSERT(inode->size == 11);
    ASSERT(memcmp(inode->data, "hello world", 11) == 0);
}

static void test_tmpfs_write_sparse(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "sparse.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_write(file, 0, "hello", 5) == 5);
    ASSERT(tmpfs_write(file, 8, "world", 5) == 5);

    tmpfs_inode_t *inode = file->private_data;

    ASSERT(inode->size == 13);
    ASSERT(memcmp(inode->data, "hello", 5) == 0);

    char *data = inode->data;

    ASSERT(data[5] == '\0');
    ASSERT(data[6] == '\0');
    ASSERT(data[7] == '\0');

    ASSERT(memcmp(data + 8, "world", 5) == 0);
}

static void test_tmpfs_write_zero_count(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "zero.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_write(file, 0, "x", 0) == 0);
}

static void test_tmpfs_write_invalid(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "invalid.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_write(NULL, 0, "x", 1) == -EINVAL);
    ASSERT(tmpfs_write(file, 0, NULL, 1) == -EINVAL);
}

static void test_tmpfs_write_directory(void)
{
    test_setup();

    ASSERT(tmpfs_write(test_root, 0, "x", 1) == -EINVAL);
}

static void test_tmpfs_write_allocation_failure(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "memory.txt");

    ASSERT(file != NULL);

    fail_krealloc = 1;

    ASSERT(tmpfs_write(file, 0, "hello", 5) == -ENOSPC);

    tmpfs_inode_t *inode = file->private_data;

    ASSERT(inode->size == 0);
    ASSERT(inode->data == NULL);

    fail_krealloc = 0;
}

static void test_tmpfs_unlink_success(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "delete.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_unlink(test_root, "delete.txt") == 0);

    vnode_t *result = NULL;

    ASSERT(tmpfs_lookup(test_root, "delete.txt", &result) == -ENOENT);
}

static void test_tmpfs_unlink_missing(void)
{
    test_setup();

    ASSERT(tmpfs_unlink(test_root, "missing.txt") == -ENOENT);
}

static void test_tmpfs_unlink_invalid(void)
{
    test_setup();

    ASSERT(tmpfs_unlink(NULL, "file") == -EINVAL);
    ASSERT(tmpfs_unlink(test_root, NULL) == -EINVAL);
}

static void test_tmpfs_unlink_special_names(void)
{
    test_setup();

    ASSERT(tmpfs_unlink(test_root, ".") == -EPERM);
    ASSERT(tmpfs_unlink(test_root, "..") == -EPERM);
}

static void test_tmpfs_unlink_non_directory(void)
{
    test_setup();

    vnode_t *file = test_create_file(test_root, "file.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_unlink(file, "anything") == -EINVAL);
}

static void test_tmpfs_unlink_non_empty_directory(void)
{
    test_setup();

    vnode_t *dir = test_create_directory(test_root, "home");

    ASSERT(dir != NULL);

    vnode_t *file = test_create_file(dir, "data.txt");

    ASSERT(file != NULL);

    ASSERT(tmpfs_unlink(test_root, "home") == -ENOTEMPTY);
}

static void test_tmpfs_unlink_empty_directory(void)
{
    test_setup();

    vnode_t *dir = test_create_directory(test_root, "empty");

    ASSERT(dir != NULL);

    ASSERT(tmpfs_unlink(test_root, "empty") == 0);

    vnode_t *result = NULL;

    ASSERT(tmpfs_lookup(test_root, "empty", &result) == -ENOENT);
}

static void test_tmpfs_tree_integrity(void)
{
    test_setup();

    vnode_t *home = test_create_directory(test_root, "home");

    ASSERT(home != NULL);

    vnode_t *file1 = test_create_file(home, "a.txt");
    vnode_t *file2 = test_create_file(home, "b.txt");

    ASSERT(file1 != NULL);
    ASSERT(file2 != NULL);

    tmpfs_inode_t *home_inode = home->private_data;
    tmpfs_inode_t *root_inode = test_root->private_data;

    ASSERT(home_inode->parent == root_inode);
    ASSERT(root_inode->first_child == home_inode);

    ASSERT(home_inode->first_child == file2->private_data);
    ASSERT(((tmpfs_inode_t *)file2->private_data)->next_sibling ==
           file1->private_data);

    ASSERT(((tmpfs_inode_t *)file1->private_data)->parent == home_inode);
}

static void test_tmpfs_name_limit(void)
{
    test_setup();

    char name[TMPFS_MAX_NAME + 16];

    memset(name, 'a', sizeof(name));
    name[sizeof(name) - 1] = '\0';

    vnode_t *file = NULL;

    ASSERT(tmpfs_create(test_root, name, &file) == 0);

    ASSERT(file != NULL);

    if (file) {
        ASSERT(strlen(file->name) <= VFS_MAX_NAME);
    }
}


int main(void)
{
    int failures_before = get_g_assert_failures();

    printf("\n=== TMPFS Unit Tests ===\n");

    printf("\n--- INITIALIZATION ---\n");
    test_tmpfs_init();
    test_tmpfs_init_failure();

    printf("\n--- MOUNT ---\n");
    test_tmpfs_mount_success();
    test_tmpfs_mount_null();
    test_tmpfs_mount_inode_allocation_failure();
    test_tmpfs_mount_vnode_allocation_failure();

    printf("\n--- LOOKUP ---\n");
    test_tmpfs_lookup_root();
    test_tmpfs_lookup_parent();
    test_tmpfs_lookup_existing();
    test_tmpfs_lookup_missing();
    test_tmpfs_lookup_invalid();
    test_tmpfs_lookup_invalid_inode();
    test_tmpfs_lookup_nested();

    printf("\n--- CREATE ---\n");
    test_tmpfs_create_success();
    test_tmpfs_create_duplicate();
    test_tmpfs_create_invalid();
    test_tmpfs_create_non_directory();
    test_tmpfs_create_invalid_inode();
    test_tmpfs_create_inode_allocation_failure();
    test_tmpfs_create_vnode_allocation_failure();

    printf("\n--- READ ---\n");
    test_tmpfs_read_success();
    test_tmpfs_read_partial();
    test_tmpfs_read_eof();
    test_tmpfs_read_zero_count();
    test_tmpfs_read_invalid();
    test_tmpfs_read_directory();

    printf("\n--- WRITE ---\n");
    test_tmpfs_write_success();
    test_tmpfs_write_overwrite();
    test_tmpfs_write_extend();
    test_tmpfs_write_sparse();
    test_tmpfs_write_zero_count();
    test_tmpfs_write_invalid();
    test_tmpfs_write_directory();
    test_tmpfs_write_allocation_failure();

    printf("\n--- UNLINK ---\n");
    test_tmpfs_unlink_success();
    test_tmpfs_unlink_missing();
    test_tmpfs_unlink_invalid();
    test_tmpfs_unlink_special_names();
    test_tmpfs_unlink_non_directory();
    test_tmpfs_unlink_non_empty_directory();
    test_tmpfs_unlink_empty_directory();

    printf("\n--- TREE INTEGRITY ---\n");
    test_tmpfs_tree_integrity();
    test_tmpfs_name_limit();

    int failures_after = get_g_assert_failures();

    if (failures_after == failures_before) {
        printf("\n=== TMPFS UNIT TESTS PASSED ===\n");
    } else {
        printf("\n=== TMPFS UNIT TESTS FAILED ===\n");
        printf("Failures: %d\n", failures_after - failures_before);
    }

    test_reset();

    return failures_after == failures_before ? 0 : 1;
}