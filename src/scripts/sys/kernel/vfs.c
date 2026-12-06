#include <stdint.h>
#include <stddef.h>
#include "vfs.h"
#include "pipe.h"
#include "tty.h"
#include "heap.h"
#include "sched.h"
#include "serial.h"
#include "string.h"

#define MAX_OPEN_FILES 256U

static struct vfs_node *vfs_root = NULL;
static struct vfs_file open_file_pool[MAX_OPEN_FILES];
static struct vfs_file *kernel_fd_table[VFS_MAX_FDS];

static struct vfs_node *tty_dev_node = NULL;
static struct vfs_node *null_dev_node = NULL;

static struct vfs_file **current_fd_table(void) {
    struct process *p = proc_current();
    if (p) {
        return p->fd_table;
    }
    return kernel_fd_table;
}

static const char *current_cwd(void) {
    struct process *p = proc_current();
    if (p && p->cwd[0] == '/') {
        return p->cwd;
    }
    return "/";
}

static void current_ids(uint32_t *uid, uint32_t *gid) {
    struct process *p = proc_current();
    if (p) {
        *uid = p->uid;
        *gid = p->gid;
    } else {
        *uid = 0;
        *gid = 0;
    }
}

static uint16_t vfs_effective_bits(const struct vfs_node *node, uint32_t uid, uint32_t gid) {
    if (!node) {
        return 0;
    }
    if (uid == 0) {
        return 07U;
    }
    if (uid == node->uid) {
        return (uint16_t)((node->mode >> 6) & 07U);
    }
    if (gid == node->gid) {
        return (uint16_t)((node->mode >> 3) & 07U);
    }
    return (uint16_t)(node->mode & 07U);
}

static int vfs_check_perm(const struct vfs_node *node, uint16_t req_perm) {
    if (!node) {
        return 0;
    }
    uint32_t uid = 0;
    uint32_t gid = 0;
    current_ids(&uid, &gid);
    uint16_t bits = vfs_effective_bits(node, uid, gid);
    return (bits & req_perm) == req_perm;
}

static struct vfs_file *alloc_vfs_file(struct vfs_node *node, uint32_t flags) {
    for (size_t i = 0; i < MAX_OPEN_FILES; i++) {
        if (!open_file_pool[i].used) {
            open_file_pool[i].used = 1;
            open_file_pool[i].node = node;
            open_file_pool[i].offset = 0;
            open_file_pool[i].flags = flags;
            open_file_pool[i].refcount = 1;
            if (node) {
                node->open_refs++;
            }
            return &open_file_pool[i];
        }
    }
    return NULL;
}

static void release_vfs_file(struct vfs_file *f) {
    if (!f || !f->used) {
        return;
    }
    if (f->refcount > 0) {
        f->refcount--;
    }
    if (f->refcount == 0) {
        struct vfs_node *node = f->node;
        f->node = NULL;
        f->offset = 0;
        f->flags = 0;
        f->used = 0;
        if (node) {
            if (node->open_refs > 0) {
                node->open_refs--;
            }
            if (node->type == VFS_PIPE) {
                pipe_node_close(node);
            } else if (node->nlink == 0 && node->open_refs == 0) {
                if (node->data) {
                    kfree(node->data);
                }
                kfree(node);
            }
        }
    }
}

static int64_t dev_tty_read(struct vfs_node *node, uint64_t offset, void *buf, size_t len) {
    (void)node;
    (void)offset;
    return tty_read(buf, len);
}

static int64_t dev_tty_write(struct vfs_node *node, uint64_t offset, const void *buf, size_t len) {
    (void)node;
    (void)offset;
    return tty_write(buf, len);
}

static int64_t dev_null_read(struct vfs_node *node, uint64_t offset, void *buf, size_t len) {
    (void)node;
    (void)offset;
    (void)buf;
    (void)len;
    return 0;
}

static int64_t dev_null_write(struct vfs_node *node, uint64_t offset, const void *buf, size_t len) {
    (void)node;
    (void)offset;
    (void)buf;
    return (int64_t)len;
}

static int64_t mem_read_fn(struct vfs_node *node, uint64_t offset, void *buf, size_t len) {
    if (!node || !buf || len == 0) {
        return 0;
    }
    if (offset >= node->size || !node->data) {
        return 0;
    }
    size_t avail = node->size - (size_t)offset;
    size_t to_copy = len < avail ? len : avail;
    memcpy(buf, node->data + (size_t)offset, to_copy);
    return (int64_t)to_copy;
}

static int64_t mem_write_fn(struct vfs_node *node, uint64_t offset, const void *buf, size_t len) {
    if (!node || !buf) {
        return -22;
    }
    if (len == 0) {
        return 0;
    }
    size_t end_pos = (size_t)offset + len;
    if (end_pos > node->cap) {
        size_t new_cap = node->cap ? node->cap : 256U;
        while (new_cap < end_pos) {
            new_cap *= 2U;
        }
        uint8_t *new_data = (uint8_t *)kmalloc(new_cap);
        if (!new_data) {
            return -12;
        }
        if (node->data && node->size > 0) {
            memcpy(new_data, node->data, node->size);
        }
        if (node->data) {
            kfree(node->data);
        }
        node->data = new_data;
        node->cap = new_cap;
    }
    memcpy(node->data + (size_t)offset, buf, len);
    if (end_pos > node->size) {
        node->size = end_pos;
    }
    return (int64_t)len;
}

int vfs_resolve_path(const char *cwd, const char *path, char *out_abs, size_t max_len) {
    if (!path || !out_abs || max_len < 2) {
        return -22;
    }

    char combined[VFS_MAX_PATH * 2];
    if (path[0] == '/') {
        strncpy(combined, path, sizeof(combined) - 1);
        combined[sizeof(combined) - 1] = '\0';
    } else {
        const char *base = (cwd && cwd[0] == '/') ? cwd : "/";
        size_t blen = strlen(base);
        if (blen + 1 + strlen(path) + 1 >= sizeof(combined)) {
            return -36;
        }
        strcpy(combined, base);
        if (blen > 1 && combined[blen - 1] != '/') {
            combined[blen++] = '/';
            combined[blen] = '\0';
        }
        strcpy(combined + strlen(combined), path);
    }

    char parts[32][VFS_MAX_NAME];
    int depth = 0;

    size_t i = 0;
    while (combined[i] != '\0') {
        while (combined[i] == '/') {
            i++;
        }
        if (combined[i] == '\0') {
            break;
        }
        char comp[VFS_MAX_NAME];
        size_t clen = 0;
        while (combined[i] != '\0' && combined[i] != '/') {
            if (clen + 1 < VFS_MAX_NAME) {
                comp[clen++] = combined[i];
            }
            i++;
        }
        comp[clen] = '\0';
        if (strcmp(comp, ".") == 0) {
            continue;
        }
        if (strcmp(comp, "..") == 0) {
            if (depth > 0) {
                depth--;
            }
            continue;
        }
        if (depth < 32) {
            strcpy(parts[depth++], comp);
        }
    }

    if (depth == 0) {
        strcpy(out_abs, "/");
        return 0;
    }

    size_t pos = 0;
    for (int d = 0; d < depth; d++) {
        size_t plen = strlen(parts[d]);
        if (pos + 1 + plen >= max_len) {
            return -36;
        }
        out_abs[pos++] = '/';
        memcpy(out_abs + pos, parts[d], plen);
        pos += plen;
    }
    out_abs[pos] = '\0';
    return 0;
}

static struct vfs_node *dir_find_child(struct vfs_node *dir, const char *name) {
    if (!dir || dir->type != VFS_DIR) {
        return NULL;
    }
    for (struct vfs_dentry *d = dir->children; d != NULL; d = d->next) {
        if (strcmp(d->name, name) == 0) {
            return d->node;
        }
    }
    return NULL;
}

static int dir_add_child(struct vfs_node *dir, const char *name, struct vfs_node *child) {
    if (!dir || dir->type != VFS_DIR || !name || !child) {
        return -22;
    }
    if (dir_find_child(dir, name)) {
        return -17;
    }
    struct vfs_dentry *d = (struct vfs_dentry *)kmalloc(sizeof(struct vfs_dentry));
    if (!d) {
        return -12;
    }
    strncpy(d->name, name, VFS_MAX_NAME - 1);
    d->name[VFS_MAX_NAME - 1] = '\0';
    d->node = child;
    d->next = dir->children;
    dir->children = d;
    child->nlink++;
    if (child->type == VFS_DIR && child->parent == NULL) {
        child->parent = dir;
    }
    return 0;
}

static struct vfs_node *dir_remove_child(struct vfs_node *dir, const char *name) {
    if (!dir || dir->type != VFS_DIR) {
        return NULL;
    }
    struct vfs_dentry *prev = NULL;
    struct vfs_dentry *curr = dir->children;
    while (curr) {
        if (strcmp(curr->name, name) == 0) {
            struct vfs_node *node = curr->node;
            if (prev) {
                prev->next = curr->next;
            } else {
                dir->children = curr->next;
            }
            kfree(curr);
            if (node && node->nlink > 0) {
                node->nlink--;
            }
            return node;
        }
        prev = curr;
        curr = curr->next;
    }
    return NULL;
}

static struct vfs_node *alloc_node(const char *name, enum vfs_type type, uint32_t uid, uint32_t gid, uint16_t mode) {
    struct vfs_node *node = (struct vfs_node *)kmalloc(sizeof(struct vfs_node));
    if (!node) {
        return NULL;
    }
    memset(node, 0, sizeof(*node));
    strncpy(node->name, name, VFS_MAX_NAME - 1);
    node->type = type;
    node->uid = uid;
    node->gid = gid;
    node->mode = mode;
    if (type == VFS_FILE) {
        node->read = mem_read_fn;
        node->write = mem_write_fn;
    }
    return node;
}

static int lookup_internal(const char *cwd, const char *path, int follow_symlinks,
                           struct vfs_node **out_node, struct vfs_node **out_parent,
                           char *out_leaf, int depth) {
    if (depth > 8) {
        return -40;
    }
    char abs[VFS_MAX_PATH];
    if (vfs_resolve_path(cwd, path, abs, sizeof(abs)) != 0) {
        return -22;
    }
    if (strcmp(abs, "/") == 0) {
        if (out_node) *out_node = vfs_root;
        if (out_parent) *out_parent = vfs_root;
        if (out_leaf) strcpy(out_leaf, "/");
        return 0;
    }

    struct vfs_node *curr = vfs_root;
    struct vfs_node *parent = vfs_root;
    char leaf[VFS_MAX_NAME];
    leaf[0] = '\0';

    size_t i = 1;
    while (abs[i] != '\0') {
        size_t clen = 0;
        while (abs[i] != '\0' && abs[i] != '/') {
            if (clen + 1 < VFS_MAX_NAME) {
                leaf[clen++] = abs[i];
            }
            i++;
        }
        leaf[clen] = '\0';
        int is_last = (abs[i] == '\0');
        if (abs[i] == '/') {
            i++;
        }
        if (curr->type != VFS_DIR) {
            return -20;
        }
        parent = curr;
        struct vfs_node *child = dir_find_child(curr, leaf);
        if (!child) {
            if (is_last && out_parent && out_leaf) {
                *out_parent = parent;
                strcpy(out_leaf, leaf);
                if (out_node) *out_node = NULL;
                return -2;
            }
            return -2;
        }
        if (child->type == VFS_SYMLINK && (!is_last || follow_symlinks)) {
            char cur_dir[VFS_MAX_PATH];
            cur_dir[0] = '/';
            cur_dir[1] = '\0';
            if (!is_last) {
                char rest[VFS_MAX_PATH];
                char resolved[VFS_MAX_PATH];
                if (child->symlink_target[0] == '/') {
                    strncpy(rest, child->symlink_target, sizeof(rest) - 1);
                    rest[sizeof(rest) - 1] = '\0';
                } else {
                    size_t prefix_len = i - clen - 1;
                    if (prefix_len == 0) prefix_len = 1;
                    memcpy(cur_dir, abs, prefix_len);
                    cur_dir[prefix_len] = '\0';
                    strncpy(rest, child->symlink_target, sizeof(rest) - 1);
                    rest[sizeof(rest) - 1] = '\0';
                }
                if (vfs_resolve_path(cur_dir, rest, resolved, sizeof(resolved)) != 0) {
                    return -22;
                }
                size_t rlen = strlen(resolved);
                if (rlen + 1 + strlen(abs + i) < sizeof(resolved)) {
                    if (rlen > 1) resolved[rlen++] = '/';
                    strcpy(resolved + rlen, abs + i);
                }
                return lookup_internal("/", resolved, follow_symlinks, out_node, out_parent, out_leaf, depth + 1);
            } else {
                const char *base_dir = "/";
                size_t prefix_len = i - clen;
                if (prefix_len > 1) {
                    memcpy(cur_dir, abs, prefix_len - 1);
                    cur_dir[prefix_len - 1] = '\0';
                    base_dir = cur_dir;
                }
                return lookup_internal(base_dir, child->symlink_target, follow_symlinks, out_node, out_parent, out_leaf, depth + 1);
            }
        }
        curr = child;
    }

    if (out_node) *out_node = curr;
    if (out_parent) *out_parent = parent;
    if (out_leaf) strcpy(out_leaf, leaf);
    return 0;
}

struct vfs_node *vfs_lookup_at(const char *cwd, const char *path, int follow_symlinks) {
    struct vfs_node *node = NULL;
    if (lookup_internal(cwd, path, follow_symlinks, &node, NULL, NULL, 0) == 0) {
        return node;
    }
    return NULL;
}

struct vfs_node *vfs_lookup(const char *path) {
    return vfs_lookup_at("/", path, 1);
}

void vfs_init(void) {
    memset(open_file_pool, 0, sizeof(open_file_pool));
    memset(kernel_fd_table, 0, sizeof(kernel_fd_table));

    vfs_root = alloc_node("/", VFS_DIR, 0, 0, 0755);
    vfs_root->parent = vfs_root;
    vfs_root->nlink = 2;

    vfs_mkdir("/dev", 0, 0, 0755);
    tty_dev_node = vfs_create_chardev("/dev/tty", 0666, dev_tty_read, dev_tty_write);
    null_dev_node = vfs_create_chardev("/dev/null", 0666, dev_null_read, dev_null_write);
    vfs_create_chardev("/dev/stdin", 0666, dev_tty_read, NULL);
    vfs_create_chardev("/dev/stdout", 0666, NULL, dev_tty_write);
    vfs_create_chardev("/dev/stderr", 0666, NULL, dev_tty_write);

    vfs_init_stdio_fds(kernel_fd_table);
    kprintf("[OK] VFS initialized (tree + pipes + /dev)\n");
}

void vfs_init_stdio_fds(struct vfs_file **proc_fds) {
    if (!proc_fds) {
        return;
    }
    for (size_t i = 0; i < VFS_MAX_FDS; i++) {
        proc_fds[i] = NULL;
    }
    struct vfs_node *in_node = vfs_lookup("/dev/stdin");
    struct vfs_node *out_node = vfs_lookup("/dev/stdout");
    struct vfs_node *err_node = vfs_lookup("/dev/stderr");
    proc_fds[0] = alloc_vfs_file(in_node, VFS_O_RDONLY);
    proc_fds[1] = alloc_vfs_file(out_node, VFS_O_WRONLY);
    proc_fds[2] = alloc_vfs_file(err_node, VFS_O_WRONLY);
}

void vfs_clone_fds(struct vfs_file **dst_fds, struct vfs_file **src_fds) {
    for (size_t i = 0; i < VFS_MAX_FDS; i++) {
        if (src_fds && src_fds[i] && src_fds[i]->used) {
            dst_fds[i] = src_fds[i];
            dst_fds[i]->refcount++;
        } else {
            dst_fds[i] = NULL;
        }
    }
}

void vfs_close_all_fds(struct vfs_file **proc_fds) {
    if (!proc_fds) {
        return;
    }
    for (size_t i = 0; i < VFS_MAX_FDS; i++) {
        if (proc_fds[i]) {
            release_vfs_file(proc_fds[i]);
            proc_fds[i] = NULL;
        }
    }
}

static struct vfs_node *ensure_node(const char *cwd, const char *path, enum vfs_type type,
                                    uint32_t uid, uint32_t gid, uint16_t mode) {
    struct vfs_node *node = NULL;
    struct vfs_node *parent = NULL;
    char leaf[VFS_MAX_NAME];
    int rc = lookup_internal(cwd, path, 1, &node, &parent, leaf, 0);
    if (rc == 0) {
        return node;
    }
    if (rc != -2 || !parent || leaf[0] == '\0') {
        return NULL;
    }
    if (!vfs_check_perm(parent, VFS_PERM_W)) {
        return NULL;
    }
    node = alloc_node(leaf, type, uid, gid, mode);
    if (!node) {
        return NULL;
    }
    if (dir_add_child(parent, leaf, node) != 0) {
        kfree(node);
        return NULL;
    }
    return node;
}

struct vfs_node *vfs_create_file(const char *path, uint32_t uid, uint32_t gid, uint16_t mode) {
    return ensure_node("/", path, VFS_FILE, uid, gid, mode);
}

struct vfs_node *vfs_mkdir(const char *path, uint32_t uid, uint32_t gid, uint16_t mode) {
    return ensure_node("/", path, VFS_DIR, uid, gid, mode);
}

struct vfs_node *vfs_create_chardev(const char *path, uint16_t mode, vfs_read_fn rfn, vfs_write_fn wfn) {
    struct vfs_node *node = ensure_node("/", path, VFS_CHARDEV, 0, 0, mode);
    if (node) {
        node->read = rfn;
        node->write = wfn;
    }
    return node;
}

int vfs_write_file(const char *path, const void *data, size_t size) {
    if (!path || (!data && size > 0)) {
        return -1;
    }
    struct vfs_node *node = vfs_lookup(path);
    if (!node) {
        node = vfs_create_file(path, 0, 0, 0644);
        if (!node) {
            return -1;
        }
    }
    if (node->type != VFS_FILE) {
        return -1;
    }
    if (node->data) {
        kfree(node->data);
        node->data = NULL;
        node->size = 0;
        node->cap = 0;
    }
    if (size > 0) {
        node->data = (uint8_t *)kmalloc(size);
        if (!node->data) {
            return -1;
        }
        memcpy(node->data, data, size);
        node->size = size;
        node->cap = size;
    }
    return 0;
}

int vfs_open_at(const char *cwd, const char *path, uint32_t flags, uint16_t mode) {
    struct vfs_node *node = NULL;
    struct vfs_node *parent = NULL;
    char leaf[VFS_MAX_NAME];
    int rc = lookup_internal(cwd, path, 1, &node, &parent, leaf, 0);

    if (rc == 0 && (flags & VFS_O_CREAT) && (flags & VFS_O_EXCL)) {
        return -17;
    }
    if (rc != 0) {
        if (rc == -2 && (flags & VFS_O_CREAT) && parent && leaf[0] != '\0') {
            if (!vfs_check_perm(parent, VFS_PERM_W)) {
                return -13;
            }
            uint32_t uid = 0;
            uint32_t gid = 0;
            current_ids(&uid, &gid);
            node = alloc_node(leaf, VFS_FILE, uid, gid, mode ? mode : 0644);
            if (!node) {
                return -12;
            }
            if (dir_add_child(parent, leaf, node) != 0) {
                kfree(node);
                return -12;
            }
        } else {
            return rc;
        }
    }

    uint32_t acc = flags & VFS_O_ACCMODE;
    if (node->type == VFS_DIR) {
        if (acc != VFS_O_RDONLY) {
            return -21;
        }
        if (!vfs_check_perm(node, VFS_PERM_R)) {
            return -13;
        }
    } else {
        uint16_t req = 0;
        if (acc == VFS_O_RDONLY) {
            req = VFS_PERM_R;
        } else if (acc == VFS_O_WRONLY) {
            req = VFS_PERM_W;
        } else {
            req = VFS_PERM_R | VFS_PERM_W;
        }
        if (!vfs_check_perm(node, req)) {
            return -13;
        }
        if ((flags & VFS_O_TRUNC) && node->type == VFS_FILE && (acc == VFS_O_WRONLY || acc == VFS_O_RDWR)) {
            node->size = 0;
        }
    }

    struct vfs_file **fdt = current_fd_table();
    for (int fd = 0; fd < (int)VFS_MAX_FDS; fd++) {
        if (!fdt[fd]) {
            struct vfs_file *f = alloc_vfs_file(node, flags);
            if (!f) {
                return -23;
            }
            if ((flags & VFS_O_APPEND) && node->type == VFS_FILE) {
                f->offset = node->size;
            }
            fdt[fd] = f;
            return fd;
        }
    }
    return -24;
}

int vfs_open(const char *path, uint32_t flags) {
    return vfs_open_at(current_cwd(), path, flags, 0644);
}

int vfs_close(int fd) {
    struct vfs_file **fdt = current_fd_table();
    if (fd < 0 || fd >= (int)VFS_MAX_FDS || !fdt[fd]) {
        return -9;
    }
    struct vfs_file *f = fdt[fd];
    fdt[fd] = NULL;
    release_vfs_file(f);
    return 0;
}

int64_t vfs_read(int fd, void *buf, size_t len) {
    struct vfs_file **fdt = current_fd_table();
    if (fd < 0 || fd >= (int)VFS_MAX_FDS || !fdt[fd] || !fdt[fd]->node) {
        return -9;
    }
    struct vfs_file *f = fdt[fd];
    struct vfs_node *node = f->node;
    if ((f->flags & VFS_O_ACCMODE) == VFS_O_WRONLY) {
        return -9;
    }
    if (!node->read) {
        return -22;
    }
    int64_t n = node->read(node, f->offset, buf, len);
    if (n > 0 && node->type == VFS_FILE) {
        f->offset += (uint64_t)n;
    }
    return n;
}

int64_t vfs_write(int fd, const void *buf, size_t len) {
    struct vfs_file **fdt = current_fd_table();
    if (fd < 0 || fd >= (int)VFS_MAX_FDS || !fdt[fd] || !fdt[fd]->node) {
        return -9;
    }
    struct vfs_file *f = fdt[fd];
    struct vfs_node *node = f->node;
    if ((f->flags & VFS_O_ACCMODE) == VFS_O_RDONLY) {
        return -9;
    }
    if (!node->write) {
        return -22;
    }
    if ((f->flags & VFS_O_APPEND) && node->type == VFS_FILE) {
        f->offset = node->size;
    }
    int64_t n = node->write(node, f->offset, buf, len);
    if (n > 0 && node->type == VFS_FILE) {
        f->offset += (uint64_t)n;
    }
    return n;
}

int64_t vfs_lseek(int fd, int64_t offset, int whence) {
    struct vfs_file **fdt = current_fd_table();
    if (fd < 0 || fd >= (int)VFS_MAX_FDS || !fdt[fd] || !fdt[fd]->node) {
        return -9;
    }
    struct vfs_file *f = fdt[fd];
    struct vfs_node *node = f->node;
    if (node->type == VFS_PIPE || node->type == VFS_CHARDEV) {
        return -29;
    }
    int64_t base = 0;
    if (whence == VFS_SEEK_SET) {
        base = 0;
    } else if (whence == VFS_SEEK_CUR) {
        base = (int64_t)f->offset;
    } else if (whence == VFS_SEEK_END) {
        base = (int64_t)node->size;
    } else {
        return -22;
    }
    int64_t next = base + offset;
    if (next < 0) {
        return -22;
    }
    f->offset = (uint64_t)next;
    return next;
}

int vfs_dup(int oldfd) {
    struct vfs_file **fdt = current_fd_table();
    if (oldfd < 0 || oldfd >= (int)VFS_MAX_FDS || !fdt[oldfd]) {
        return -9;
    }
    for (int fd = 0; fd < (int)VFS_MAX_FDS; fd++) {
        if (!fdt[fd]) {
            fdt[fd] = fdt[oldfd];
            fdt[fd]->refcount++;
            return fd;
        }
    }
    return -24;
}

int vfs_dup2(int oldfd, int newfd) {
    struct vfs_file **fdt = current_fd_table();
    if (oldfd < 0 || oldfd >= (int)VFS_MAX_FDS || !fdt[oldfd]) {
        return -9;
    }
    if (newfd < 0 || newfd >= (int)VFS_MAX_FDS) {
        return -9;
    }
    if (oldfd == newfd) {
        return newfd;
    }
    if (fdt[newfd]) {
        release_vfs_file(fdt[newfd]);
        fdt[newfd] = NULL;
    }
    fdt[newfd] = fdt[oldfd];
    fdt[newfd]->refcount++;
    return newfd;
}

int vfs_pipe(int fds[2]) {
    if (!fds) {
        return -22;
    }
    struct vfs_node *rnode = NULL;
    struct vfs_node *wnode = NULL;
    int rc = pipe_create_nodes(&rnode, &wnode);
    if (rc != 0) {
        return rc;
    }
    struct vfs_file **fdt = current_fd_table();
    int rfd = -1;
    int wfd = -1;
    for (int fd = 0; fd < (int)VFS_MAX_FDS; fd++) {
        if (!fdt[fd]) {
            if (rfd < 0) {
                rfd = fd;
            } else {
                wfd = fd;
                break;
            }
        }
    }
    if (rfd < 0 || wfd < 0) {
        pipe_node_close(rnode);
        pipe_node_close(wnode);
        return -24;
    }
    struct vfs_file *rf = alloc_vfs_file(rnode, VFS_O_RDONLY);
    struct vfs_file *wf = alloc_vfs_file(wnode, VFS_O_WRONLY);
    if (!rf || !wf) {
        if (rf) release_vfs_file(rf); else pipe_node_close(rnode);
        if (wf) release_vfs_file(wf); else pipe_node_close(wnode);
        return -23;
    }
    rnode->open_refs = 1;
    wnode->open_refs = 1;
    fdt[rfd] = rf;
    fdt[wfd] = wf;
    fds[0] = rfd;
    fds[1] = wfd;
    return 0;
}

int vfs_ioctl(int fd, uint64_t req, void *arg) {
    struct vfs_file **fdt = current_fd_table();
    if (fd < 0 || fd >= (int)VFS_MAX_FDS || !fdt[fd] || !fdt[fd]->node) {
        return -9;
    }
    struct vfs_node *node = fdt[fd]->node;
    if (node->type == VFS_CHARDEV && (node->read == dev_tty_read || node->write == dev_tty_write)) {
        return tty_ioctl(req, arg);
    }
    return -25;
}

static void fill_stat(const struct vfs_node *node, struct vfs_stat *st) {
    st->type = (uint32_t)node->type;
    st->mode = node->mode;
    st->uid = node->uid;
    st->gid = node->gid;
    st->size = (uint64_t)node->size;
    st->nlink = node->nlink;
}

int vfs_stat_at(const char *cwd, const char *path, struct vfs_stat *st, int follow_symlinks) {
    if (!path || !st) {
        return -22;
    }
    struct vfs_node *node = vfs_lookup_at(cwd, path, follow_symlinks);
    if (!node) {
        return -2;
    }
    fill_stat(node, st);
    return 0;
}

int vfs_stat(const char *path, struct vfs_stat *st) {
    return vfs_stat_at(current_cwd(), path, st, 1);
}

int vfs_fstat(int fd, struct vfs_stat *st) {
    struct vfs_file **fdt = current_fd_table();
    if (fd < 0 || fd >= (int)VFS_MAX_FDS || !fdt[fd] || !fdt[fd]->node || !st) {
        return -9;
    }
    fill_stat(fdt[fd]->node, st);
    return 0;
}

int vfs_mkdir_at(const char *cwd, const char *path, uint32_t uid, uint32_t gid, uint16_t mode) {
    struct vfs_node *node = NULL;
    struct vfs_node *parent = NULL;
    char leaf[VFS_MAX_NAME];
    int rc = lookup_internal(cwd, path, 1, &node, &parent, leaf, 0);
    if (rc == 0) {
        return -17;
    }
    if (rc != -2 || !parent || leaf[0] == '\0') {
        return rc;
    }
    if (!vfs_check_perm(parent, VFS_PERM_W)) {
        return -13;
    }
    node = alloc_node(leaf, VFS_DIR, uid, gid, mode ? mode : 0755);
    if (!node) {
        return -12;
    }
    node->parent = parent;
    if (dir_add_child(parent, leaf, node) != 0) {
        kfree(node);
        return -12;
    }
    return 0;
}

int vfs_rmdir_at(const char *cwd, const char *path) {
    struct vfs_node *node = NULL;
    struct vfs_node *parent = NULL;
    char leaf[VFS_MAX_NAME];
    int rc = lookup_internal(cwd, path, 0, &node, &parent, leaf, 0);
    if (rc != 0) {
        return rc;
    }
    if (node == vfs_root) {
        return -16;
    }
    if (node->type != VFS_DIR) {
        return -20;
    }
    if (node->children != NULL) {
        return -39;
    }
    if (!vfs_check_perm(parent, VFS_PERM_W)) {
        return -13;
    }
    dir_remove_child(parent, leaf);
    if (node->nlink == 0 && node->open_refs == 0) {
        kfree(node);
    }
    return 0;
}

int vfs_unlink_at(const char *cwd, const char *path) {
    struct vfs_node *node = NULL;
    struct vfs_node *parent = NULL;
    char leaf[VFS_MAX_NAME];
    int rc = lookup_internal(cwd, path, 0, &node, &parent, leaf, 0);
    if (rc != 0) {
        return rc;
    }
    if (node->type == VFS_DIR) {
        return -21;
    }
    if (!vfs_check_perm(parent, VFS_PERM_W)) {
        return -13;
    }
    dir_remove_child(parent, leaf);
    if (node->nlink == 0 && node->open_refs == 0) {
        if (node->data) {
            kfree(node->data);
        }
        kfree(node);
    }
    return 0;
}

int vfs_unlink(const char *path) {
    return vfs_unlink_at(current_cwd(), path);
}

int vfs_link_at(const char *cwd, const char *oldpath, const char *newpath) {
    struct vfs_node *target = vfs_lookup_at(cwd, oldpath, 1);
    if (!target) {
        return -2;
    }
    if (target->type == VFS_DIR) {
        return -1;
    }
    struct vfs_node *dst = NULL;
    struct vfs_node *parent = NULL;
    char leaf[VFS_MAX_NAME];
    int rc = lookup_internal(cwd, newpath, 0, &dst, &parent, leaf, 0);
    if (rc == 0) {
        return -17;
    }
    if (rc != -2 || !parent || leaf[0] == '\0') {
        return rc;
    }
    if (!vfs_check_perm(parent, VFS_PERM_W)) {
        return -13;
    }
    return dir_add_child(parent, leaf, target);
}

int vfs_symlink_at(const char *cwd, const char *target, const char *linkpath, uint32_t uid, uint32_t gid) {
    if (!target || !linkpath) {
        return -22;
    }
    struct vfs_node *dst = NULL;
    struct vfs_node *parent = NULL;
    char leaf[VFS_MAX_NAME];
    int rc = lookup_internal(cwd, linkpath, 0, &dst, &parent, leaf, 0);
    if (rc == 0) {
        return -17;
    }
    if (rc != -2 || !parent || leaf[0] == '\0') {
        return rc;
    }
    if (!vfs_check_perm(parent, VFS_PERM_W)) {
        return -13;
    }
    struct vfs_node *node = alloc_node(leaf, VFS_SYMLINK, uid, gid, 0777);
    if (!node) {
        return -12;
    }
    strncpy(node->symlink_target, target, VFS_MAX_PATH - 1);
    node->size = strlen(node->symlink_target);
    if (dir_add_child(parent, leaf, node) != 0) {
        kfree(node);
        return -12;
    }
    return 0;
}

int64_t vfs_readlink_at(const char *cwd, const char *path, char *buf, size_t bufsiz) {
    if (!path || !buf || bufsiz == 0) {
        return -22;
    }
    struct vfs_node *node = vfs_lookup_at(cwd, path, 0);
    if (!node) {
        return -2;
    }
    if (node->type != VFS_SYMLINK) {
        return -22;
    }
    size_t len = strlen(node->symlink_target);
    size_t n = len < bufsiz ? len : bufsiz;
    memcpy(buf, node->symlink_target, n);
    return (int64_t)n;
}

int vfs_rename_at(const char *cwd, const char *oldpath, const char *newpath) {
    struct vfs_node *src_node = NULL;
    struct vfs_node *src_parent = NULL;
    char src_leaf[VFS_MAX_NAME];
    int rc = lookup_internal(cwd, oldpath, 0, &src_node, &src_parent, src_leaf, 0);
    if (rc != 0 || src_node == vfs_root) {
        return rc != 0 ? rc : -16;
    }

    struct vfs_node *dst_node = NULL;
    struct vfs_node *dst_parent = NULL;
    char dst_leaf[VFS_MAX_NAME];
    rc = lookup_internal(cwd, newpath, 0, &dst_node, &dst_parent, dst_leaf, 0);
    if (rc == 0) {
        if (dst_node->type == VFS_DIR) {
            return -21;
        }
        dir_remove_child(dst_parent, dst_leaf);
        if (dst_node->nlink == 0 && dst_node->open_refs == 0) {
            if (dst_node->data) kfree(dst_node->data);
            kfree(dst_node);
        }
    } else if (rc != -2 || !dst_parent || dst_leaf[0] == '\0') {
        return rc;
    }

    dir_remove_child(src_parent, src_leaf);
    strncpy(src_node->name, dst_leaf, VFS_MAX_NAME - 1);
    src_node->parent = dst_parent;
    return dir_add_child(dst_parent, dst_leaf, src_node);
}

int vfs_chmod_at(const char *cwd, const char *path, uint16_t mode) {
    struct vfs_node *node = vfs_lookup_at(cwd, path, 1);
    if (!node) {
        return -2;
    }
    uint32_t uid = 0;
    uint32_t gid = 0;
    current_ids(&uid, &gid);
    if (uid != 0 && uid != node->uid) {
        return -1;
    }
    node->mode = mode & 07777U;
    return 0;
}

int vfs_getdents(int fd, struct vfs_dirent *out, size_t max_entries) {
    struct vfs_file **fdt = current_fd_table();
    if (fd < 0 || fd >= (int)VFS_MAX_FDS || !fdt[fd] || !fdt[fd]->node || !out) {
        return -9;
    }
    struct vfs_file *f = fdt[fd];
    if (f->node->type != VFS_DIR) {
        return -20;
    }
    size_t skip = (size_t)f->offset;
    size_t idx = 0;
    size_t count = 0;

    if (idx >= skip && count < max_entries) {
        out[count].type = VFS_DIR;
        strcpy(out[count].name, ".");
        count++;
    }
    idx++;

    if (idx >= skip && count < max_entries) {
        out[count].type = VFS_DIR;
        strcpy(out[count].name, "..");
        count++;
    }
    idx++;

    for (struct vfs_dentry *d = f->node->children; d != NULL && count < max_entries; d = d->next) {
        if (idx >= skip) {
            out[count].type = (uint32_t)d->node->type;
            strncpy(out[count].name, d->name, VFS_MAX_NAME - 1);
            out[count].name[VFS_MAX_NAME - 1] = '\0';
            count++;
        }
        idx++;
    }

    f->offset += count;
    return (int)count;
}

int vfs_ls(const char *path) {
    struct vfs_node *dir = vfs_lookup(path && path[0] ? path : "/");
    if (!dir || dir->type != VFS_DIR) {
        return -1;
    }
    for (struct vfs_dentry *d = dir->children; d != NULL; d = d->next) {
        char kind = (d->node->type == VFS_DIR) ? 'd' : 'f';
        kprintf("  %c %s mode=%o uid=%u gid=%u size=%u\n",
                kind, d->name, (uint32_t)d->node->mode,
                d->node->uid, d->node->gid, (uint32_t)d->node->size);
    }
    return 0;
}

static void list_recursive(struct vfs_node *dir, const char *prefix) {
    for (struct vfs_dentry *d = dir->children; d != NULL; d = d->next) {
        char kind = (d->node->type == VFS_DIR) ? 'd' : 'f';
        kprintf("[VFS] %c %s/%s\n", kind, strcmp(prefix, "/") == 0 ? "" : prefix, d->name);
        if (d->node->type == VFS_DIR) {
            char sub[VFS_MAX_PATH];
            if (strcmp(prefix, "/") == 0) {
                strcpy(sub, "/");
                strncpy(sub + 1, d->name, sizeof(sub) - 2);
            } else {
                strncpy(sub, prefix, sizeof(sub) - 1);
                size_t l = strlen(sub);
                if (l + 1 + strlen(d->name) < sizeof(sub)) {
                    sub[l] = '/';
                    strcpy(sub + l + 1, d->name);
                }
            }
            list_recursive(d->node, sub);
        }
    }
}

void vfs_list_nodes(void) {
    if (vfs_root) {
        list_recursive(vfs_root, "/");
    }
}
