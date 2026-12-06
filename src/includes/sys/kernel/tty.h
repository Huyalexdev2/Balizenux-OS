#ifndef BALIZENUX_TTY_H
#define BALIZENUX_TTY_H

#include <stdint.h>
#include <stddef.h>

#define TTY_ICANON 0x0002U
#define TTY_ECHO   0x0008U
#define TTY_ISIG   0x0001U
#define TTY_ICRNL  0x0100U

#define TCGETS     0x5401UL
#define TCSETS     0x5402UL
#define TCSETSW    0x5403UL
#define TCSETSF    0x5404UL
#define TIOCGWINSZ 0x5413UL

struct tty_termios {
    uint32_t c_iflag;
    uint32_t c_oflag;
    uint32_t c_cflag;
    uint32_t c_lflag;
    uint8_t  c_line;
    uint8_t  c_cc[32];
};

struct tty_winsize {
    uint16_t ws_row;
    uint16_t ws_col;
    uint16_t ws_xpixel;
    uint16_t ws_ypixel;
};

void tty_init(void);
void tty_input_char(char c);
void tty_poll_input(void);
int64_t tty_read(void *buf, size_t len);
int64_t tty_write(const void *buf, size_t len);
int tty_ioctl(uint64_t req, void *arg);

#endif
