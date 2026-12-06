#ifndef BALIZENUX_SERIAL_H
#define BALIZENUX_SERIAL_H

#include <stdarg.h>
#include <stdint.h>

#define COM1_PORT 0x3F8

void serial_init(void);
void serial_enable_rx_irq(void);
int serial_has_char(void);
char serial_read_char(void);
void serial_putc(char c);
void kputs(const char *s);
void kprintf(const char *fmt, ...);

#endif
