#ifndef BALIZENUX_ARCH_H
#define BALIZENUX_ARCH_H

#include <stdint.h>

void outb(uint16_t port, uint8_t val);
void outw(uint16_t port, uint16_t val);
uint8_t inb(uint16_t port);
uint16_t inw(uint16_t port);
void cpu_cli(void);
void cpu_hlt(void);
void cpu_halt_forever(void) __attribute__((noreturn));
void cpu_triple_fault(void) __attribute__((noreturn));

#endif
