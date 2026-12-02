#include <fs/vfs.h>

static filesystem_t *registered_fs[MAX_FILESYSTEMS];
static vnode_t root_vnode;

static const char *next_component(const char *path, char *name) {
    size_t len = 0;

    while (*path == '/') {
        path++;
    }

    if (*path == '\0') {
        return NULL;
    }

    while (*path != '\0' && *path != '/') {
        if (len < VFS_MAX_NAME) {
            name[len++] = *path;
        }
        path++;
    }

    name[len] = '\0';
    return path;
}

static vnode_t *mounted_root(vnode_t *node) {
    if (node && node->mounted_here) {
        return node->mounted_here->root;
    }

    return node;
}

vnode_t *vnode_alloc(void) {
    vnode_t *vnode = (vnode_t *)kmalloc(sizeof(vnode_t));

    if (!vnode) return NULL;

    for (int i = 0; i < VFS_MAX_NAME + 1; i++) {
        vnode->name[i] = '\0';
    }

    vnode->type = VNODE_DIR;
    vnode->ops = NULL;

    vnode->inode = 0;
    vnode->refcount = 1;
    vnode->private_data = NULL;
    vnode->mounted_here = NULL;
    vnode->parent = NULL;

    return vnode;
}

void vfs_init(void) {
    for (int i = 0; i < MAX_FILESYSTEMS; i++) {
        registered_fs[i] = NULL;
    }

    root_vnode.type = VNODE_DIR;
    root_vnode.name[0] = '/';
    root_vnode.name[1] = '\0';
    root_vnode.inode = 1;
    root_vnode.refcount = 1;
    root_vnode.ops = NULL;
    root_vnode.private_data = NULL;
    root_vnode.mounted_here = NULL;
    root_vnode.parent = &root_vnode;
}

int vfs_register_fs(filesystem_t *fs) {
    if (!fs || !fs->name || !fs->mount) {
        return -EINVAL;
    }

    for (int i = 0; i < MAX_FILESYSTEMS; i++) {
        if (registered_fs[i] &&
            strcmp(registered_fs[i]->name, fs->name) == 0) {
            return -EEXIST;
        }
    }

    for (int i = 0; i < MAX_FILESYSTEMS; i++) {
        if (!registered_fs[i]) {
            registered_fs[i] = fs;
            return 0;
        }
    }

    return -ENOSPC;
}

filesystem_t *vfs_find_fs(const char *name) {
    if (!name) {
        return NULL;
    }

    for (int i = 0; i < MAX_FILESYSTEMS; i++) {
        if (registered_fs[i] &&
            strcmp(registered_fs[i]->name, name) == 0) {
            return registered_fs[i];
        }
    }

    return NULL;
}

int vfs_lookup(const char *path, vnode_t **result) {
    vnode_t *current;
    const char *next;
    char name[VFS_MAX_NAME + 1];

    if (!path || !result || path[0] != '/') {
        return -EINVAL;
    }

    current = mounted_root(&root_vnode);
    next = path;

    while ((next = next_component(next, name)) != NULL) {
        vnode_t *child = NULL;

        current = mounted_root(current);
        if (!current->ops || !current->ops->lookup) {
            return -ENOTDIR;
        }

        int err = current->ops->lookup(current, name, &child);
        if (err < 0) {
            return err;
        }

        current = child;
    }

    *result = mounted_root(current);
    return 0;
}

mount_t *alloc_mount(filesystem_t *fs,
                     vnode_t *mountpoint,
                     vnode_t *root,
                     void *device) {
    mount_t *mnt = kmalloc(sizeof(mount_t));

    if (!mnt) {
        return NULL;
    }

    mnt->fs = fs;
    mnt->root = root;
    mnt->mountpoint = mountpoint;
    mnt->private_data = NULL;
    mnt->device = device;

    return mnt;
}

int vfs_mount(const char *path, const char *fs_name, void *device) {
    filesystem_t *fs = vfs_find_fs(fs_name);
    vnode_t *mountpoint = NULL;
    vnode_t *root = NULL;
    mount_t *mnt;
    int err;

    if (!fs) {
        return -ENODEV;
    }

    err = vfs_lookup(path, &mountpoint);
    if (err < 0) {
        return err;
    }

    err = fs->mount(device, &root);
    if (err < 0) {
        return err;
    }

    if (!root) {
        return -EINVAL;
    }

    mnt = alloc_mount(fs, mountpoint, root, device);
    if (!mnt) {
        return -ENOMEM;
    }

    root->parent = mountpoint;
    mountpoint->mounted_here = mnt;

    return 0;
}

int vfs_open(process_t *current_proc, const char *path, int flags) {
    vnode_t *vnode;
    int err;

    err = vfs_lookup(path, &vnode);
    if (err < 0) {
        return err;
    }

    int fd = process_alloc_fd(current_proc);
    if (fd < 0) {
        return fd;
    }

    file_t *f = file_create(vnode, flags);
    if (!f) {
        return -ENOMEM;
    }

    current_proc->files[fd] = f;

    return fd;
}

int vfs_close(process_t *current_proc, int fd) {
    if (!current_proc)
        return -EINVAL;

    if (fd < 0 || fd >= OPEN_MAX)
        return -EBADF;

    file_t *f = process_get_file(current_proc, fd);
    if (!f) return -ENOENT;

    current_proc->files[fd] = NULL;

    f->refcount--;
    if (f->refcount == 0) file_destroy(f);

    return 0;
}   

ssize_t vfs_read(process_t *proc, int fd, void *buf, size_t count)
{
    if (!proc)
        return -EINVAL;

    if (count == 0)
        return 0;

    if (!buf)
        return -EFAULT;

    file_t *file = process_get_file(proc, fd);

    if (!file)
        return -EBADF;

    int access_mode = file->flags & O_ACCMODE;

    if (access_mode != O_RDONLY &&
        access_mode != O_RDWR)
        return -EACCES;

    vnode_t *vnode = file->node;

    if (!vnode)
        return -EINVAL;

    if (!vnode->ops || !vnode->ops->read)
        return -ENOSYS;

    ssize_t bytes_read = vnode->ops->read(
        vnode,
        file->offset,
        buf,
        count
    );

    if (bytes_read < 0)
        return bytes_read;

    file->offset += bytes_read;

    return bytes_read;
}

ssize_t vfs_write(process_t *proc, int fd, const void *buf, size_t count)
{
    if (!proc)
        return -EINVAL;

    if (count == 0)
        return 0;

    if (!buf)
        return -EINVAL;

    file_t *file = process_get_file(proc, fd);
    if (!file)
        return -EBADF;

    int access_mode = file->flags & O_ACCMODE;

    if (access_mode != O_WRONLY &&
        access_mode != O_RDWR)
        return -EACCES;

    vnode_t *vnode = file->node;

    if (!vnode)
        return -EINVAL;

    if (!vnode->ops || !vnode->ops->write)
        return -ENOSYS;

    ssize_t bytes_write = vnode->ops->write(
        vnode,
        file->offset,
        buf,
        count
    );

    if (bytes_write < 0)
        return bytes_write;

    file->offset += bytes_write;

    return bytes_write;
}

int vfs_create(process_t *proc, const char *path, vnode_t **result) {
    vnode_t *current;
    vnode_t *child;
    const char *next;
    char name[VFS_MAX_NAME + 1];

    if (!path || !result || path[0] != '/') {
        return -EINVAL;
    }

    if (strcmp(path, "/") == 0) {
        return -EEXIST;
    }

    current = mounted_root(&root_vnode);
    next = path;

    while (1) {
        const char *component_end;

        component_end = next_component(next, name);
        if (!component_end) {
            return -EINVAL;
        }

        next = component_end;

        while (*next == '/') {
            next++;
        }

        current = mounted_root(current);

        if (*next == '\0') {
            break;
        }

        if (!current->ops || !current->ops->lookup) {
            return -ENOTDIR;
        }

        child = NULL;

        if (current->ops->lookup(current, name, &child) < 0) {
            return -ENOENT;
        }

        if (!child) {
            return -ENOENT;
        }

        current = child;
    }

    if (!current->ops || !current->ops->create) {
        return -ENOSYS;
    }

    child = NULL;

    if (current->ops->lookup(current, name, &child) == 0) {
        return -EEXIST;
    }

    if (current->ops->create(current, name, &child) < 0) {
        return -EIO;
    }

    if (!child) {
        return -EINVAL;
    }

    *result = child;
    return 0;
}
