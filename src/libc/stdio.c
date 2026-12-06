#include <stdarg.h>
#include <stdint.h>
#include "stdio.h"
#include "unistd.h"
#include "string.h"

struct fmt_buf {
    char *dst;
    size_t cap;
    size_t pos;
    int to_stdout;
};

static void out_char(struct fmt_buf *b, char c) {
    if (b->to_stdout) {
        write(1, &c, 1);
        b->pos++;
        return;
    }
    if (b->dst && b->cap > 0) {
        if (b->pos + 1 < b->cap) {
            b->dst[b->pos] = c;
        }
    }
    b->pos++;
}

static void out_str(struct fmt_buf *b, const char *s) {
    if (!s) {
        s = "(null)";
    }
    for (size_t i = 0; s[i] != '\0'; i++) {
        out_char(b, s[i]);
    }
}

static void out_uint(struct fmt_buf *b, uint64_t val, uint32_t base, int prefix) {
    char tmp[65];
    const char *digits = "0123456789abcdef";
    if (prefix) {
        out_str(b, "0x");
    }
    if (val == 0) {
        out_char(b, '0');
        return;
    }
    size_t idx = 0;
    while (val > 0 && idx < sizeof(tmp)) {
        tmp[idx++] = digits[val % base];
        val /= base;
    }
    while (idx > 0) {
        out_char(b, tmp[--idx]);
    }
}

static void out_int(struct fmt_buf *b, int64_t val) {
    if (val < 0) {
        out_char(b, '-');
        uint64_t mag = (uint64_t)(-(val + 1)) + 1ULL;
        out_uint(b, mag, 10, 0);
    } else {
        out_uint(b, (uint64_t)val, 10, 0);
    }
}

int vsnprintf(char *str, size_t size, const char *fmt, va_list args) {
    struct fmt_buf b;
    b.dst = str;
    b.cap = size;
    b.pos = 0;
    b.to_stdout = 0;

    if (!fmt) {
        if (str && size > 0) {
            str[0] = '\0';
        }
        return 0;
    }

    for (size_t i = 0; fmt[i] != '\0'; i++) {
        if (fmt[i] != '%') {
            out_char(&b, fmt[i]);
            continue;
        }
        i++;
        if (fmt[i] == '\0') {
            break;
        }
        if (fmt[i] == 's') {
            out_str(&b, va_arg(args, const char *));
        } else if (fmt[i] == 'c') {
            out_char(&b, (char)va_arg(args, int));
        } else if (fmt[i] == 'd' || fmt[i] == 'i') {
            out_int(&b, (int64_t)va_arg(args, int));
        } else if (fmt[i] == 'u') {
            out_uint(&b, (uint64_t)va_arg(args, uint32_t), 10, 0);
        } else if (fmt[i] == 'o') {
            out_uint(&b, (uint64_t)va_arg(args, uint32_t), 8, 0);
        } else if (fmt[i] == 'x') {
            out_uint(&b, (uint64_t)va_arg(args, uint32_t), 16, 0);
        } else if (fmt[i] == 'p') {
            out_uint(&b, (uint64_t)(uintptr_t)va_arg(args, void *), 16, 1);
        } else if (fmt[i] == 'l' && fmt[i + 1] == 'l') {
            i += 2;
            if (fmt[i] == 'u') {
                out_uint(&b, va_arg(args, uint64_t), 10, 0);
            } else if (fmt[i] == 'x') {
                out_uint(&b, va_arg(args, uint64_t), 16, 0);
            } else if (fmt[i] == 'd' || fmt[i] == 'i') {
                out_int(&b, va_arg(args, int64_t));
            } else {
                out_str(&b, "%ll");
                if (fmt[i] != '\0') {
                    out_char(&b, fmt[i]);
                } else {
                    break;
                }
            }
        } else if (fmt[i] == '%') {
            out_char(&b, '%');
        } else {
            out_char(&b, '%');
            out_char(&b, fmt[i]);
        }
    }

    if (str && size > 0) {
        size_t end = b.pos < size ? b.pos : size - 1;
        str[end] = '\0';
    }

    return (int)b.pos;
}

int snprintf(char *str, size_t size, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int ret = vsnprintf(str, size, fmt, args);
    va_end(args);
    return ret;
}

int vprintf(const char *fmt, va_list args) {
    char tmp[512];
    int n = vsnprintf(tmp, sizeof(tmp), fmt, args);
    if (n > 0) {
        size_t to_write = (size_t)n < sizeof(tmp) - 1 ? (size_t)n : sizeof(tmp) - 1;
        write(1, tmp, to_write);
    }
    return n;
}

int printf(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    int ret = vprintf(fmt, args);
    va_end(args);
    return ret;
}

int putchar(int c) {
    char ch = (char)c;
    if (write(1, &ch, 1) != 1) {
        return EOF;
    }
    return (unsigned char)ch;
}

int puts(const char *s) {
    if (!s) {
        s = "(null)";
    }
    size_t len = strlen(s);
    if (len > 0 && write(1, s, len) < 0) {
        return EOF;
    }
    if (putchar('\n') == EOF) {
        return EOF;
    }
    return 0;
}
