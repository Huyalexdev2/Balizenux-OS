#ifndef BALIZENUX_VFS_H
#define BALIZENUX_VFS_H

#include <stdint.h>
#include <stddef.h>

#define VFS_MAX_NAME  128U
#define VFS_MAX_PATH  256U
#define VFS_MAX_FDS   32U

#define VFS_O_RDONLY  0x0000U
#define VFS_O_WRONLY  0x0001U
#define VFS_O_RDWR    0x0002U
#define VFS_O_ACCMODE 0x0003U
#define VFS_O_CREAT   0x0040U
#define VFS_O_EXCL    0x0080U
#define VFS_O_TRUNC   0x0200U
#define VFS_O_APPEND  0x0400U

#define VFS_SEEK_SET  0
#define VFS_SEEK_CUR  1
#define VFS_SEEK_END  2

#define VFS_PERM_R 04U
#define VFS_PERM_W 02U
#define VFS_PERM_X 01U

enum vfs_type {
    VFS_FILE = 1,
    VFS_DIR,
    VFS_CHARDEV,
    VFS_PIPE,
    VFS_SYMLINK
};

struct vfs_node;
struct pipe_obj;

typedef int64_t (*vfs_read_fn)(struct vfs_node *node, uint64_t offset, void *buf, size_t len);
typedef int64_t (*vfs_write_fn)(struct vfs_node *node, uint64_t offset, const void *buf, size_t len);

struct vfs_dentry {
    char name[VFS_MAX_NAME];
    struct vfs_node *node;
    struct vfs_dentry *next;
};

struct vfs_node {
    char name[VFS_MAX_NAME];
    enum vfs_type type;
    uint32_t uid;
    uint32_t gid;
    uint16_t mode;
    uint32_t nlink;
    uint32_t open_refs;
    uint8_t *data;
    size_t size;
    size_t cap;
    char symlink_target[VFS_MAX_PATH];
    struct pipe_obj *pipe;
    int pipe_is_write;
    vfs_read_fn read;
    vfs_write_fn write;
    struct vfs_node *parent;
    struct vfs_dentry *children;
};

struct vfs_file {
    struct vfs_node *node;
    uint64_t offset;
    uint32_t flags;
    uint32_t refcount;
    int used;
};

struct vfs_stat {
    uint32_t type;
    uint32_t mode;
    uint32_t uid;
    uint32_t gid;
    uint64_t size;
    uint32_t nlink;
};

struct vfs_dirent {
    uint32_t type;
    char name[VFS_MAX_NAME];
};

void vfs_init(void);
void vfs_init_stdio_fds(struct vfs_file **proc_fds);
void vfs_clone_fds(struct vfs_file **dst_fds, struct vfs_file **src_fds);
void vfs_close_all_fds(struct vfs_file **proc_fds);

int vfs_resolve_path(const char *cwd, const char *path, char *out_abs, size_t max_len);
struct vfs_node *vfs_lookup_at(const char *cwd, const char *path, int follow_symlinks);
struct vfs_node *vfs_lookup(const char *path);
struct vfs_node *vfs_create_file(const char *path, uint32_t uid, uint32_t gid, uint16_t mode);
struct vfs_node *vfs_mkdir(const char *path, uint32_t uid, uint32_t gid, uint16_t mode);
struct vfs_node *vfs_create_chardev(const char *path, uint16_t mode, vfs_read_fn rfn, vfs_write_fn wfn);
int vfs_write_file(const char *path, const void *data, size_t size);

int vfs_open_at(const char *cwd, const char *path, uint32_t flags, uint16_t mode);
int vfs_open(const char *path, uint32_t flags);
int vfs_close(int fd);
int64_t vfs_read(int fd, void *buf, size_t len);
int64_t vfs_write(int fd, const void *buf, size_t len);
int64_t vfs_lseek(int fd, int64_t offset, int whence);
int vfs_dup(int oldfd);
int vfs_dup2(int oldfd, int newfd);
int vfs_pipe(int fds[2]);
int vfs_ioctl(int fd, uint64_t req, void *arg);

int vfs_stat_at(const char *cwd, const char *path, struct vfs_stat *st, int follow_symlinks);
int vfs_stat(const char *path, struct vfs_stat *st);
int vfs_fstat(int fd, struct vfs_stat *st);
int vfs_mkdir_at(const char *cwd, const char *path, uint32_t uid, uint32_t gid, uint16_t mode);
int vfs_rmdir_at(const char *cwd, const char *path);
int vfs_unlink_at(const char *cwd, const char *path);
int vfs_unlink(const char *path);
int vfs_link_at(const char *cwd, const char *oldpath, const char *newpath);
int vfs_symlink_at(const char *cwd, const char *target, const char *linkpath, uint32_t uid, uint32_t gid);
int64_t vfs_readlink_at(const char *cwd, const char *path, char *buf, size_t bufsiz);
int vfs_rename_at(const char *cwd, const char *oldpath, const char *newpath);
int vfs_chmod_at(const char *cwd, const char *path, uint16_t mode);
int vfs_getdents(int fd, struct vfs_dirent *out, size_t max_entries);

int vfs_ls(const char *path);
void vfs_list_nodes(void);

#endif
