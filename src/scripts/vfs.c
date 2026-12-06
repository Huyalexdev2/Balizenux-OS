#include <stdint.h>
#include <stddef.h>
#include "vfs.h"
#include "heap.h"
#include "sched.h"
#include "irq.h"
#include "serial.h"

static struct vfs_node *vfs_root_list = NULL;
static struct vfs_file fd_table[VFS_MAX_FDS];
static struct vfs_node dev_stdin_node;
static struct vfs_node dev_stdout_node;
static struct vfs_node dev_stderr_node;

static int str_eq(const char *a, const char *b) {
    if (!a || !b) {
        return 0;
    }
    size_t i = 0;
    while (a[i] && b[i]) {
        if (a[i] != b[i]) {
            return 0;
        }
        i++;
    }
    return a[i] == b[i];
}

static void str_copy_bounded(char *dst, const char *src, size_t max_len) {
    if (!dst || max_len == 0) {
        return;
    }
    size_t i = 0;
    while (src && src[i] && i + 1 < max_len) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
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
    struct thread *cur = sched_current();
    uint32_t uid = cur ? cur->uid : 0U;
    uint32_t gid = cur ? cur->gid : 0U;
    uint16_t bits = vfs_effective_bits(node, uid, gid);
    return (bits & req_perm) == req_perm;
}

static int64_t stdin_read_fn(struct vfs_node *node, uint64_t offset, void *buf, size_t len) {
    (void)node;
    (void)offset;
    if (!buf || len == 0) {
        return 0;
    }
    char *out = (char *)buf;
    out[0] = kbd_getchar();
    return 1;
}

static int64_t stdout_write_fn(struct vfs_node *node, uint64_t offset, const void *buf, size_t len) {
    (void)node;
    (void)offset;
    if (!buf || len == 0) {
        return 0;
    }
    const char *in = (const char *)buf;
    for (size_t i = 0; i < len; i++) {
        serial_putc(in[i]);
    }
    return (int64_t)len;
}

static int64_t mem_read_fn(struct vfs_node *node, uint64_t offset, void *buf, size_t len) {
    if (!node || !buf || len == 0) {
        return 0;
    }
    if (!vfs_check_perm(node, VFS_PERM_R)) {
        return -13;
    }
    if (offset >= node->size || !node->data) {
        return 0;
    }
    size_t avail = node->size - (size_t)offset;
    size_t to_copy = len < avail ? len : avail;
    uint8_t *dst = (uint8_t *)buf;
    for (size_t i = 0; i < to_copy; i++) {
        dst[i] = node->data[(size_t)offset + i];
    }
    return (int64_t)to_copy;
}

static int64_t mem_write_fn(struct vfs_node *node, uint64_t offset, const void *buf, size_t len) {
    if (!node || !buf || len == 0) {
        return 0;
    }
    if (!vfs_check_perm(node, VFS_PERM_W)) {
        return -13;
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
        for (size_t i = 0; i < node->size; i++) {
            new_data[i] = node->data ? node->data[i] : 0;
        }
        if (node->data) {
            kfree(node->data);
        }
        node->data = new_data;
        node->cap = new_cap;
    }
    const uint8_t *src = (const uint8_t *)buf;
    for (size_t i = 0; i < len; i++) {
        node->data[(size_t)offset + i] = src[i];
    }
    if (end_pos > node->size) {
        node->size = end_pos;
    }
    return (int64_t)len;
}

void vfs_init(void) {
    vfs_root_list = NULL;
    for (size_t i = 0; i < VFS_MAX_FDS; i++) {
        fd_table[i].node = NULL;
        fd_table[i].offset = 0;
        fd_table[i].flags = 0;
        fd_table[i].used = 0;
    }

    str_copy_bounded(dev_stdin_node.name, "/dev/stdin", VFS_MAX_NAME);
    dev_stdin_node.type = VFS_CHARDEV;
    dev_stdin_node.uid = 0;
    dev_stdin_node.gid = 0;
    dev_stdin_node.mode = 0666;
    dev_stdin_node.read = stdin_read_fn;
    dev_stdin_node.write = NULL;

    str_copy_bounded(dev_stdout_node.name, "/dev/stdout", VFS_MAX_NAME);
    dev_stdout_node.type = VFS_CHARDEV;
    dev_stdout_node.uid = 0;
    dev_stdout_node.gid = 0;
    dev_stdout_node.mode = 0666;
    dev_stdout_node.read = NULL;
    dev_stdout_node.write = stdout_write_fn;

    str_copy_bounded(dev_stderr_node.name, "/dev/stderr", VFS_MAX_NAME);
    dev_stderr_node.type = VFS_CHARDEV;
    dev_stderr_node.uid = 0;
    dev_stderr_node.gid = 0;
    dev_stderr_node.mode = 0666;
    dev_stderr_node.read = NULL;
    dev_stderr_node.write = stdout_write_fn;

    fd_table[0].node = &dev_stdin_node;
    fd_table[0].used = 1;

    fd_table[1].node = &dev_stdout_node;
    fd_table[1].used = 1;

    fd_table[2].node = &dev_stderr_node;
    fd_table[2].used = 1;

    kprintf("[OK] VFS initialized (fd 0..2 ready)\n");
}

static struct vfs_node *vfs_alloc_node(const char *path, enum vfs_type type, uint32_t uid, uint32_t gid, uint16_t mode) {
    if (!path || path[0] == '\0') {
        return NULL;
    }
    struct vfs_node *existing = vfs_lookup(path);
    if (existing) {
        return existing;
    }

    struct vfs_node *node = (struct vfs_node *)kmalloc(sizeof(struct vfs_node));
    if (!node) {
        return NULL;
    }

    str_copy_bounded(node->name, path, VFS_MAX_NAME);
    node->type = type;
    node->uid = uid;
    node->gid = gid;
    node->mode = mode;
    node->data = NULL;
    node->size = 0;
    node->cap = 0;
    node->read = (type == VFS_FILE) ? mem_read_fn : NULL;
    node->write = (type == VFS_FILE) ? mem_write_fn : NULL;
    node->next = vfs_root_list;
    vfs_root_list = node;

    return node;
}

struct vfs_node *vfs_create_file(const char *path, uint32_t uid, uint32_t gid, uint16_t mode) {
    return vfs_alloc_node(path, VFS_FILE, uid, gid, mode);
}

struct vfs_node *vfs_mkdir(const char *path, uint32_t uid, uint32_t gid, uint16_t mode) {
    return vfs_alloc_node(path, VFS_DIR, uid, gid, mode);
}

struct vfs_node *vfs_lookup(const char *path) {
    if (!path) {
        return NULL;
    }
    if (str_eq(path, "/dev/stdin")) {
        return &dev_stdin_node;
    }
    if (str_eq(path, "/dev/stdout")) {
        return &dev_stdout_node;
    }
    if (str_eq(path, "/dev/stderr")) {
        return &dev_stderr_node;
    }

    struct vfs_node *curr = vfs_root_list;
    while (curr) {
        if (str_eq(curr->name, path)) {
            return curr;
        }
        curr = curr->next;
    }
    return NULL;
}

int vfs_open(const char *path, uint32_t flags) {
    struct vfs_node *node = vfs_lookup(path);
    if (!node) {
        return -2;
    }

    uint16_t req = 0;
    uint32_t acc = flags & 0x3U;
    if (acc == VFS_O_RDONLY) {
        req |= VFS_PERM_R;
    } else if (acc == VFS_O_WRONLY) {
        req |= VFS_PERM_W;
    } else {
        req |= VFS_PERM_R | VFS_PERM_W;
    }

    if (!vfs_check_perm(node, req)) {
        return -13;
    }

    for (int fd = 3; fd < (int)VFS_MAX_FDS; fd++) {
        if (!fd_table[fd].used) {
            fd_table[fd].node = node;
            fd_table[fd].offset = 0;
            fd_table[fd].flags = flags;
            fd_table[fd].used = 1;
            return fd;
        }
    }

    return -24;
}

int vfs_close(int fd) {
    if (fd < 3 || fd >= (int)VFS_MAX_FDS || !fd_table[fd].used) {
        return -9;
    }
    fd_table[fd].node = NULL;
    fd_table[fd].offset = 0;
    fd_table[fd].flags = 0;
    fd_table[fd].used = 0;
    return 0;
}

int64_t vfs_read(int fd, void *buf, size_t len) {
    if (fd < 0 || fd >= (int)VFS_MAX_FDS || !fd_table[fd].used || !fd_table[fd].node) {
        return -9;
    }
    struct vfs_node *node = fd_table[fd].node;
    if (!node->read) {
        return -22;
    }
    int64_t n = node->read(node, fd_table[fd].offset, buf, len);
    if (n > 0 && node->type == VFS_FILE) {
        fd_table[fd].offset += (uint64_t)n;
    }
    return n;
}

int64_t vfs_write(int fd, const void *buf, size_t len) {
    if (fd < 0 || fd >= (int)VFS_MAX_FDS || !fd_table[fd].used || !fd_table[fd].node) {
        return -9;
    }
    struct vfs_node *node = fd_table[fd].node;
    if (!node->write) {
        return -22;
    }
    int64_t n = node->write(node, fd_table[fd].offset, buf, len);
    if (n > 0 && node->type == VFS_FILE) {
        fd_table[fd].offset += (uint64_t)n;
    }
    return n;
}

void vfs_list_nodes(void) {
    struct vfs_node *curr = vfs_root_list;
    while (curr) {
        char kind = (curr->type == VFS_DIR) ? 'd' : 'f';
        kprintf("[VFS] %c mode=%u uid=%u gid=%u size=%u %s\n",
                kind,
                (uint32_t)curr->mode,
                curr->uid,
                curr->gid,
                (uint32_t)curr->size,
                curr->name);
        curr = curr->next;
    }
}
