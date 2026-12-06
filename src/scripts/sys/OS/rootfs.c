#include <stdint.h>
#include <stddef.h>
#include "rootfs.h"
#include "vfs.h"
#include "serial.h"
#include "string.h"

struct tar_header {
    char name[100];
    char mode[8];
    char uid[8];
    char gid[8];
    char size[12];
    char mtime[12];
    char chksum[8];
    char typeflag;
    char linkname[100];
    char magic[6];
    char version[2];
    char uname[32];
    char gname[32];
    char devmajor[8];
    char devminor[8];
    char prefix[155];
    char pad[12];
} __attribute__((packed));

static uint64_t parse_octal(const char *s, size_t len) {
    uint64_t val = 0;
    for (size_t i = 0; i < len && s[i] != '\0'; i++) {
        if (s[i] >= '0' && s[i] <= '7') {
            val = (val << 3) | (uint64_t)(s[i] - '0');
        }
    }
    return val;
}

static void mkdir_p(const char *abs_path, uint16_t mode) {
    char tmp[VFS_MAX_PATH];
    size_t len = strlen(abs_path);
    if (len == 0 || len >= sizeof(tmp)) {
        return;
    }
    strcpy(tmp, abs_path);
    for (size_t i = 1; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            vfs_mkdir(tmp, 0, 0, mode);
            tmp[i] = '/';
        }
    }
    vfs_mkdir(tmp, 0, 0, mode);
}

static void ensure_parent_dirs(const char *abs_path) {
    char tmp[VFS_MAX_PATH];
    strncpy(tmp, abs_path, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';
    char *slash = strrchr(tmp, '/');
    if (slash && slash != tmp) {
        *slash = '\0';
        mkdir_p(tmp, 0755);
    }
}

static void unpack_initrd(const uint8_t *base, uint64_t size) {
    if (!base || size < 512) {
        return;
    }
    uint64_t off = 0;
    uint32_t count = 0;
    while (off + 512 <= size) {
        const struct tar_header *hdr = (const struct tar_header *)(base + off);
        if (hdr->name[0] == '\0') {
            break;
        }
        uint64_t fsize = parse_octal(hdr->size, sizeof(hdr->size));
        uint16_t mode = (uint16_t)parse_octal(hdr->mode, sizeof(hdr->mode));
        if (mode == 0) {
            mode = (hdr->typeflag == '5') ? 0755 : 0644;
        }

        char raw_path[VFS_MAX_PATH];
        raw_path[0] = '\0';
        if (hdr->prefix[0] != '\0') {
            strncpy(raw_path, hdr->prefix, 155);
            raw_path[155] = '\0';
            size_t pl = strlen(raw_path);
            if (pl + 1 < sizeof(raw_path)) {
                raw_path[pl] = '/';
                strncpy(raw_path + pl + 1, hdr->name, 100);
                raw_path[sizeof(raw_path) - 1] = '\0';
            }
        } else {
            strncpy(raw_path, hdr->name, 100);
            raw_path[100] = '\0';
        }

        const char *p = raw_path;
        if (p[0] == '.' && p[1] == '/') {
            p += 2;
        } else if (p[0] == '.') {
            p += 1;
        }
        while (*p == '/') {
            p++;
        }

        if (*p != '\0') {
            char abs[VFS_MAX_PATH];
            abs[0] = '/';
            strncpy(abs + 1, p, sizeof(abs) - 2);
            abs[sizeof(abs) - 1] = '\0';
            size_t alen = strlen(abs);
            while (alen > 1 && abs[alen - 1] == '/') {
                abs[--alen] = '\0';
            }

            if (hdr->typeflag == '5') {
                mkdir_p(abs, mode);
            } else if (hdr->typeflag == '2') {
                ensure_parent_dirs(abs);
                char target[101];
                memcpy(target, hdr->linkname, 100);
                target[100] = '\0';
                vfs_symlink_at("/", target, abs, 0, 0);
            } else if (hdr->typeflag == '0' || hdr->typeflag == '\0') {
                ensure_parent_dirs(abs);
                struct vfs_node *node = vfs_create_file(abs, 0, 0, mode);
                if (node) {
                    node->mode = mode;
                    if (fsize > 0 && off + 512 + fsize <= size) {
                        vfs_write_file(abs, base + off + 512, (size_t)fsize);
                    }
                    count++;
                }
            }
        }

        uint64_t blocks = (fsize + 511ULL) / 512ULL;
        off += 512ULL + blocks * 512ULL;
    }
    kprintf("[OS] Unpacked %u initrd files into rootfs\n", count);
}

void os_rootfs_init(const struct boot_info *bi) {
    mkdir_p("/bin", 0755);
    mkdir_p("/sbin", 0755);
    mkdir_p("/etc", 0755);
    mkdir_p("/root", 0700);
    mkdir_p("/home", 0755);
    mkdir_p("/home/user", 0755);
    mkdir_p("/dev", 0755);
    mkdir_p("/tmp", 0777);
    mkdir_p("/var", 0755);
    mkdir_p("/usr", 0755);
    mkdir_p("/usr/bin", 0755);
    mkdir_p("/usr/lib", 0755);
    mkdir_p("/usr/include", 0755);
    mkdir_p("/usr/include/sys", 0755);
    mkdir_p("/usr/include/balizenux", 0755);
    mkdir_p("/usr/include/c++", 0755);

    struct vfs_node *huser = vfs_lookup("/home/user");
    if (huser) {
        huser->uid = 1000;
        huser->gid = 1000;
    }

    if (bi && bi->initrd_phys != 0 && bi->initrd_size > 0) {
        const uint8_t *initrd = (const uint8_t *)(uintptr_t)(bi->initrd_phys + bi->hhdm_offset);
        unpack_initrd(initrd, bi->initrd_size);
    }

    kprintf("[OS] Root filesystem hierarchy mounted\n");
}

static void write_cfg(const char *path, const char *content, uint16_t mode) {
    struct vfs_node *n = vfs_create_file(path, 0, 0, mode);
    if (n) {
        n->mode = mode;
        vfs_write_file(path, content, strlen(content));
    }
}

void os_config_init(void) {
    write_cfg("/etc/hostname", "balizenux\n", 0644);
    write_cfg("/etc/passwd",
              "root:x:0:0:root:/root:/bin/bash\n"
              "user:x:1000:1000:user:/home/user:/bin/bash\n",
              0644);
    write_cfg("/etc/group",
              "root:x:0:\n"
              "user:x:1000:\n",
              0644);
    write_cfg("/etc/profile",
              "export PATH=/bin:/usr/bin\n"
              "export HOSTNAME=balizenux\n"
              "export TERM=xterm-256color\n"
              "if [ -f /etc/bash.bashrc ]; then\n"
              "    . /etc/bash.bashrc\n"
              "fi\n",
              0644);
    write_cfg("/etc/bash.bashrc",
              "export PATH=/bin:/usr/bin\n"
              "export PS1='\\e[1;32m\\u@\\h\\e[0m - \\e[1;34m\\w\\e[0m \\e[1;31m\\$\\e[0m '\n",
              0644);
    write_cfg("/root/.bashrc",
              "export PATH=/bin:/usr/bin\n"
              "export HOME=/root\n"
              "export USER=root\n"
              "export HOSTNAME=balizenux\n"
              "export PS1='\\e[1;32m\\u@\\h\\e[0m - \\e[1;34m\\w\\e[0m \\e[1;31m\\$\\e[0m '\n",
              0644);
    write_cfg("/etc/motd",
              "Welcome to Balizenux OS (Xmize Kernel x86_64)\n",
              0644);

    kprintf("[OS] Configuration files initialized (/etc/*, /root/.bashrc)\n");
}
