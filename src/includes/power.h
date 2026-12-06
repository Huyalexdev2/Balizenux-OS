#ifndef BALIZENUX_POWER_H
#define BALIZENUX_POWER_H

#include <stdint.h>

void power_init(void *rsdp_addr, uint64_t hhdm_offset);
void power_reboot(void) __attribute__((noreturn));
void power_shutdown(void) __attribute__((noreturn));

#endif
