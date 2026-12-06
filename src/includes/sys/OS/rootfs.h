#ifndef BALIZENUX_ROOTFS_H
#define BALIZENUX_ROOTFS_H

#include "boot_info.h"

void os_rootfs_init(const struct boot_info *bi);
void os_config_init(void);

#endif
