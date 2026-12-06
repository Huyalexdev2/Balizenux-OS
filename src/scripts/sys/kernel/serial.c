#include <stddef.h>
#include "serial.h"
#include "arch.h"

static int serial_is_transmit_empty(void) {
    return (inb(COM1_PORT + 5) & 0x20) != 0;
}

void serial_init(void) {
    outb(COM1_PORT + 1, 0x00);
    outb(COM1_PORT + 3, 0x80);
    outb(COM1_PORT + 0, 0x03);
    outb(COM1_PORT + 1, 0x00);
    outb(COM1_PORT + 3, 0x03);
    outb(COM1_PORT + 2, 0xC7);
    outb(COM1_PORT + 4, 0x0B);
}

void serial_enable_rx_irq(void) {
    outb(COM1_PORT + 1, 0x01);
}

int serial_has_char(void) {
    return (inb(COM1_PORT + 5) & 0x01) != 0;
}

char serial_read_char(void) {
    return (char)inb(COM1_PORT);
}

void serial_putc(char c) {
    if (c == '\n') {
        while (!serial_is_transmit_empty()) {}
        outb(COM1_PORT, '\r');
    }
    while (!serial_is_transmit_empty()) {}
    outb(COM1_PORT, (uint8_t)c);
}

void kputs(const char *s) {
    if (!s) {
        s = "(null)";
    }
    while (*s) {
        serial_putc(*s++);
    }
}

static void kput_uint(uint64_t val, uint32_t base, int prefix_hex) {
    static const char digits[] = "0123456789abcdef";
    char buf[32];
    size_t i = 0;

    if (prefix_hex && base == 16) {
        kputs("0x");
    }

    if (val == 0) {
        serial_putc('0');
        return;
    }

    while (val > 0 && i < sizeof(buf)) {
        buf[i++] = digits[val % base];
        val /= base;
    }

    while (i > 0) {
        serial_putc(buf[--i]);
    }
}

static void kput_int(int64_t val) {
    if (val < 0) {
        serial_putc('-');
        kput_uint((uint64_t)(-(val + 1)) + 1, 10, 0);
        return;
    }
    kput_uint((uint64_t)val, 10, 0);
}

void kprintf(const char *fmt, ...) {
    if (!fmt) {
        return;
    }

    va_list args;
    va_start(args, fmt);

    for (size_t i = 0; fmt[i] != '\0'; i++) {
        if (fmt[i] != '%') {
            serial_putc(fmt[i]);
            continue;
        }

        i++;
        if (fmt[i] == '\0') {
            break;
        }

        if (fmt[i] == 's') {
            kputs(va_arg(args, const char *));
        } else if (fmt[i] == 'c') {
            serial_putc((char)va_arg(args, int));
        } else if (fmt[i] == 'd' || fmt[i] == 'i') {
            kput_int(va_arg(args, int));
        } else if (fmt[i] == 'u') {
            kput_uint(va_arg(args, uint32_t), 10, 0);
        } else if (fmt[i] == 'x') {
            kput_uint(va_arg(args, uint32_t), 16, 0);
        } else if (fmt[i] == 'p') {
            kput_uint((uintptr_t)va_arg(args, void *), 16, 1);
        } else if (fmt[i] == 'o') {
            kput_uint(va_arg(args, uint32_t), 8, 0);
        } else if (fmt[i] == 'l' && fmt[i + 1] == 'l') {
            i += 2;
            if (fmt[i] == 'u') {
                kput_uint(va_arg(args, uint64_t), 10, 0);
            } else if (fmt[i] == 'x') {
                kput_uint(va_arg(args, uint64_t), 16, 0);
            } else if (fmt[i] == 'd' || fmt[i] == 'i') {
                kput_int(va_arg(args, int64_t));
            } else {
                serial_putc('%');
                serial_putc('l');
                serial_putc('l');
                if (fmt[i]) {
                    serial_putc(fmt[i]);
                } else {
                    break;
                }
            }
        } else if (fmt[i] == '%') {
            serial_putc('%');
        } else {
            serial_putc('%');
            serial_putc(fmt[i]);
        }
    }

    va_end(args);
}
