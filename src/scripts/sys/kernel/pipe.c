#include "pipe.h"
#include "vfs.h"
#include "heap.h"
#include "sched.h"
#include "string.h"

int pipe_create_nodes(struct vfs_node **out_read, struct vfs_node **out_write) {
    if (!out_read || !out_write) {
        return -22;
    }

    struct pipe_obj *p = (struct pipe_obj *)kmalloc(sizeof(struct pipe_obj));
    struct vfs_node *rnode = (struct vfs_node *)kmalloc(sizeof(struct vfs_node));
    struct vfs_node *wnode = (struct vfs_node *)kmalloc(sizeof(struct vfs_node));
    if (!p || !rnode || !wnode) {
        if (p) kfree(p);
        if (rnode) kfree(rnode);
        if (wnode) kfree(wnode);
        return -12;
    }

    memset(p, 0, sizeof(*p));
    p->readers = 1;
    p->writers = 1;

    memset(rnode, 0, sizeof(*rnode));
    strcpy(rnode->name, "pipe_r");
    rnode->type = VFS_PIPE;
    rnode->mode = 0600;
    rnode->nlink = 1;
    rnode->open_refs = 1;
    rnode->pipe = p;
    rnode->pipe_is_write = 0;
    rnode->read = pipe_node_read;

    memset(wnode, 0, sizeof(*wnode));
    strcpy(wnode->name, "pipe_w");
    wnode->type = VFS_PIPE;
    wnode->mode = 0600;
    wnode->nlink = 1;
    wnode->open_refs = 1;
    wnode->pipe = p;
    wnode->pipe_is_write = 1;
    wnode->write = pipe_node_write;

    *out_read = rnode;
    *out_write = wnode;
    return 0;
}

int64_t pipe_node_read(struct vfs_node *node, uint64_t offset, void *buf, size_t len) {
    (void)offset;
    if (!node || !node->pipe || !buf) {
        return -22;
    }
    if (len == 0) {
        return 0;
    }
    struct pipe_obj *p = node->pipe;
    while (p->count == 0) {
        if (p->writers <= 0) {
            return 0;
        }
        sched_yield();
    }
    uint8_t *dst = (uint8_t *)buf;
    size_t read_n = 0;
    while (read_n < len && p->count > 0) {
        dst[read_n++] = p->buf[p->tail];
        p->tail = (p->tail + 1U) % PIPE_BUF_SIZE;
        p->count--;
    }
    return (int64_t)read_n;
}

int64_t pipe_node_write(struct vfs_node *node, uint64_t offset, const void *buf, size_t len) {
    (void)offset;
    if (!node || !node->pipe || !buf) {
        return -22;
    }
    if (len == 0) {
        return 0;
    }
    struct pipe_obj *p = node->pipe;
    const uint8_t *src = (const uint8_t *)buf;
    size_t written = 0;
    while (written < len) {
        if (p->readers <= 0) {
            return written > 0 ? (int64_t)written : -32;
        }
        if (p->count == PIPE_BUF_SIZE) {
            sched_yield();
            continue;
        }
        while (written < len && p->count < PIPE_BUF_SIZE) {
            p->buf[p->head] = src[written++];
            p->head = (p->head + 1U) % PIPE_BUF_SIZE;
            p->count++;
        }
    }
    return (int64_t)written;
}

void pipe_node_close(struct vfs_node *node) {
    if (!node || !node->pipe) {
        return;
    }
    struct pipe_obj *p = node->pipe;
    if (node->pipe_is_write) {
        if (p->writers > 0) p->writers--;
    } else {
        if (p->readers > 0) p->readers--;
    }
    int dead = (p->readers <= 0 && p->writers <= 0);
    kfree(node);
    if (dead) {
        kfree(p);
    }
}
