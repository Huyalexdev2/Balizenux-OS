#include "tty.h"
#include "serial.h"
#include "sched.h"
#include "string.h"

#define TTY_RAW_BUF_SIZE  1024U
#define TTY_LINE_BUF_SIZE 1024U

static volatile char raw_buf[TTY_RAW_BUF_SIZE];
static volatile uint32_t raw_head = 0;
static volatile uint32_t raw_tail = 0;

static char line_buf[TTY_LINE_BUF_SIZE];
static size_t line_len = 0;
static size_t line_pos = 0;
static int line_ready = 0;
static int line_eof = 0;

static struct tty_termios g_termios;

void tty_init(void) {
    memset(&g_termios, 0, sizeof(g_termios));
    g_termios.c_iflag = TTY_ICRNL;
    g_termios.c_lflag = TTY_ICANON | TTY_ECHO | TTY_ISIG;
    raw_head = 0;
    raw_tail = 0;
    line_len = 0;
    line_pos = 0;
    line_ready = 0;
    line_eof = 0;
    kprintf("[OK] TTY initialized\n");
}

void tty_input_char(char c) {
    uint32_t next = (raw_head + 1U) % TTY_RAW_BUF_SIZE;
    if (next != raw_tail) {
        raw_buf[raw_head] = c;
        raw_head = next;
    }
}

void tty_poll_input(void) {
    while (serial_has_char()) {
        tty_input_char(serial_read_char());
    }
}

static int raw_has_char(void) {
    tty_poll_input();
    return raw_head != raw_tail;
}

static char raw_pop_char(void) {
    while (!raw_has_char()) {
        sched_yield();
        __asm__ volatile ("sti; hlt");
    }
    char c = raw_buf[raw_tail];
    raw_tail = (raw_tail + 1U) % TTY_RAW_BUF_SIZE;
    return c;
}

int64_t tty_read(void *buf, size_t len) {
    if (!buf || len == 0) {
        return 0;
    }
    char *out = (char *)buf;

    if (!(g_termios.c_lflag & TTY_ICANON)) {
        char c = raw_pop_char();
        if ((g_termios.c_iflag & TTY_ICRNL) && c == '\r') {
            c = '\n';
        }
        if (g_termios.c_lflag & TTY_ECHO) {
            serial_putc(c);
        }
        out[0] = c;
        return 1;
    }

    while (!line_ready) {
        char c = raw_pop_char();
        if ((g_termios.c_iflag & TTY_ICRNL) && c == '\r') {
            c = '\n';
        }
        if (c == 0x04) {
            if (line_len == 0) {
                line_eof = 1;
                line_ready = 1;
                break;
            }
            line_ready = 1;
            break;
        }
        if (c == '\b' || c == 0x7F) {
            if (line_len > 0) {
                line_len--;
                if (g_termios.c_lflag & TTY_ECHO) {
                    serial_putc('\b');
                    serial_putc(' ');
                    serial_putc('\b');
                }
            }
            continue;
        }
        if (line_len + 1 < TTY_LINE_BUF_SIZE) {
            line_buf[line_len++] = c;
            if (g_termios.c_lflag & TTY_ECHO) {
                serial_putc(c);
            }
        }
        if (c == '\n') {
            line_ready = 1;
        }
    }

    if (line_eof && line_pos >= line_len) {
        line_eof = 0;
        line_ready = 0;
        line_len = 0;
        line_pos = 0;
        return 0;
    }

    size_t avail = line_len - line_pos;
    size_t to_copy = len < avail ? len : avail;
    memcpy(out, line_buf + line_pos, to_copy);
    line_pos += to_copy;
    if (line_pos >= line_len) {
        line_len = 0;
        line_pos = 0;
        line_ready = 0;
    }
    return (int64_t)to_copy;
}

int64_t tty_write(const void *buf, size_t len) {
    if (!buf || len == 0) {
        return 0;
    }
    const char *in = (const char *)buf;
    for (size_t i = 0; i < len; i++) {
        serial_putc(in[i]);
    }
    return (int64_t)len;
}

int tty_ioctl(uint64_t req, void *arg) {
    if (req == TCGETS) {
        if (!arg) return -14;
        memcpy(arg, &g_termios, sizeof(g_termios));
        return 0;
    }
    if (req == TCSETS || req == TCSETSW || req == TCSETSF) {
        if (!arg) return -14;
        memcpy(&g_termios, arg, sizeof(g_termios));
        if (req == TCSETSF) {
            raw_head = 0;
            raw_tail = 0;
            line_len = 0;
            line_pos = 0;
            line_ready = 0;
        }
        return 0;
    }
    if (req == TIOCGWINSZ) {
        if (!arg) return -14;
        struct tty_winsize ws;
        ws.ws_row = 24;
        ws.ws_col = 80;
        ws.ws_xpixel = 0;
        ws.ws_ypixel = 0;
        memcpy(arg, &ws, sizeof(ws));
        return 0;
    }
    return -22;
}
