#ifndef BALIZENUX_OS_H
#define BALIZENUX_OS_H

#include "boot_info.h"

void os_main(const struct boot_info *bi) __attribute__((noreturn));

#endif
