#ifndef BALIZENUX_PIPE_H
#define BALIZENUX_PIPE_H

#include <stdint.h>
#include <stddef.h>

#define PIPE_BUF_SIZE 4096U

struct pipe_obj {
    uint8_t  buf[PIPE_BUF_SIZE];
    uint32_t head;
    uint32_t tail;
    uint32_t count;
    int      readers;
    int      writers;
};

struct vfs_node;

int pipe_create_nodes(struct vfs_node **out_read, struct vfs_node **out_write);
int64_t pipe_node_read(struct vfs_node *node, uint64_t offset, void *buf, size_t len);
int64_t pipe_node_write(struct vfs_node *node, uint64_t offset, const void *buf, size_t len);
void pipe_node_close(struct vfs_node *node);

#endif
