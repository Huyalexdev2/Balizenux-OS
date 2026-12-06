#ifndef BALIZENUX_VFS_H
#define BALIZENUX_VFS_H

#include <stdint.h>
#include <stddef.h>

#define VFS_MAX_NAME 64U
#define VFS_MAX_FDS  32U

#define VFS_O_RDONLY 0U
#define VFS_O_WRONLY 1U
#define VFS_O_RDWR   2U

#define VFS_PERM_R 04U
#define VFS_PERM_W 02U
#define VFS_PERM_X 01U

enum vfs_type {
    VFS_FILE = 1,
    VFS_DIR,
    VFS_CHARDEV
};

struct vfs_node;

typedef int64_t (*vfs_read_fn)(struct vfs_node *node, uint64_t offset, void *buf, size_t len);
typedef int64_t (*vfs_write_fn)(struct vfs_node *node, uint64_t offset, const void *buf, size_t len);

struct vfs_node {
    char name[VFS_MAX_NAME];
    enum vfs_type type;
    uint32_t uid;
    uint32_t gid;
    uint16_t mode;
    uint8_t *data;
    size_t size;
    size_t cap;
    vfs_read_fn read;
    vfs_write_fn write;
    struct vfs_node *next;
};

struct vfs_file {
    struct vfs_node *node;
    uint64_t offset;
    uint32_t flags;
    int used;
};

void vfs_init(void);
struct vfs_node *vfs_create_file(const char *path, uint32_t uid, uint32_t gid, uint16_t mode);
struct vfs_node *vfs_mkdir(const char *path, uint32_t uid, uint32_t gid, uint16_t mode);
struct vfs_node *vfs_lookup(const char *path);
int vfs_open(const char *path, uint32_t flags);
int vfs_close(int fd);
int64_t vfs_read(int fd, void *buf, size_t len);
int64_t vfs_write(int fd, const void *buf, size_t len);
void vfs_list_nodes(void);

#endif
