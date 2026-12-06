#include <stdint.h>
#include "irq.h"
#include "sched.h"
#include "tty.h"
#include "serial.h"

#define PIC1_CMD  0x20
#define PIC1_DATA 0x21
#define PIC2_CMD  0xA0
#define PIC2_DATA 0xA1
#define PIC_EOI   0x20

#define PIT_CH0   0x40
#define PIT_CMD   0x43
#define PIT_FREQ  1193182U

#define KBD_DATA  0x60
#define KBD_STAT  0x64

#define KBD_BUF_SIZE 256U

static volatile uint64_t pit_ticks = 0;
static volatile char kbd_buf[KBD_BUF_SIZE];
static volatile uint32_t kbd_head = 0;
static volatile uint32_t kbd_tail = 0;
static volatile int shift_pressed = 0;
static volatile int ctrl_pressed = 0;

static const char scancode_lower[128] = {
    0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b', '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0, 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0, '*', 0, ' ', 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, '7', '8', '9', '-', '4', '5', '6', '+', '1',
    '2', '3', '0', '.', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

static const char scancode_upper[128] = {
    0, 27, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b', '\t',
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0, 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0, '*', 0, ' ', 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, '7', '8', '9', '-', '4', '5', '6', '+', '1',
    '2', '3', '0', '.', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

static inline void outb_irq(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb_irq(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static void kbd_push_char(char c) {
    if (!c) {
        return;
    }
    uint32_t next = (kbd_head + 1U) % KBD_BUF_SIZE;
    if (next != kbd_tail) {
        kbd_buf[kbd_head] = c;
        kbd_head = next;
    }
    tty_input_char(c);
}

static void pic_remap(uint8_t offset1, uint8_t offset2) {
    outb_irq(PIC1_CMD, 0x11);
    outb_irq(PIC2_CMD, 0x11);

    outb_irq(PIC1_DATA, offset1);
    outb_irq(PIC2_DATA, offset2);

    outb_irq(PIC1_DATA, 4);
    outb_irq(PIC2_DATA, 2);

    outb_irq(PIC1_DATA, 0x01);
    outb_irq(PIC2_DATA, 0x01);

    outb_irq(PIC1_DATA, 0xFF);
    outb_irq(PIC2_DATA, 0xFF);
}

static void pic_send_eoi(uint8_t irq) {
    if (irq >= 8) {
        outb_irq(PIC2_CMD, PIC_EOI);
    }
    outb_irq(PIC1_CMD, PIC_EOI);
}

static void pit_init(uint32_t hz) {
    if (hz == 0) {
        hz = 100;
    }
    uint16_t divisor = (uint16_t)(PIT_FREQ / hz);
    outb_irq(PIT_CMD, 0x36);
    outb_irq(PIT_CH0, (uint8_t)(divisor & 0xFF));
    outb_irq(PIT_CH0, (uint8_t)((divisor >> 8) & 0xFF));
}

static void kbd_handle_scancode(uint8_t sc) {
    if (sc == 0x2A || sc == 0x36) {
        shift_pressed = 1;
        return;
    }
    if (sc == 0xAA || sc == 0xB6) {
        shift_pressed = 0;
        return;
    }
    if (sc == 0x1D) {
        ctrl_pressed = 1;
        return;
    }
    if (sc == 0x9D) {
        ctrl_pressed = 0;
        return;
    }
    if (sc & 0x80) {
        return;
    }

    char c = shift_pressed ? scancode_upper[sc & 0x7F] : scancode_lower[sc & 0x7F];
    if (c && ctrl_pressed && c >= 'a' && c <= 'z') {
        c = (char)(c - 'a' + 1);
    }
    if (c) {
        kbd_push_char(c);
    }
}

void irq_init(void) {
    pic_remap(32, 40);
    pit_init(100);
    serial_enable_rx_irq();
    outb_irq(PIC1_DATA, inb_irq(PIC1_DATA) & (uint8_t)~((1U << 0) | (1U << 1) | (1U << 4)));
    kprintf("[OK] IRQ/PIT/KBD/COM1 initialized (100Hz)\n");
}

void irq_handler(struct interrupt_frame *frame) {
    if (frame->vector >= 32 && frame->vector < 48) {
        uint8_t irq = (uint8_t)(frame->vector - 32);

        if (irq == 0) {
            pit_ticks++;
            pic_send_eoi(irq);
            sched_tick();
            return;
        }
        if (irq == 1) {
            if (inb_irq(KBD_STAT) & 0x01) {
                uint8_t scancode = inb_irq(KBD_DATA);
                kbd_handle_scancode(scancode);
            }
        } else if (irq == 4) {
            tty_poll_input();
        }

        pic_send_eoi(irq);
    }
}

uint64_t timer_get_ticks(void) {
    return pit_ticks;
}

void timer_sleep_ticks(uint64_t wait_ticks) {
    uint64_t target = pit_ticks + wait_ticks;
    while (pit_ticks < target) {
        __asm__ volatile ("sti; hlt");
    }
}

int kbd_has_char(void) {
    tty_poll_input();
    return kbd_head != kbd_tail;
}

char kbd_getchar(void) {
    while (kbd_head == kbd_tail) {
        __asm__ volatile ("sti; hlt");
    }
    char c = kbd_buf[kbd_tail];
    kbd_tail = (kbd_tail + 1U) % KBD_BUF_SIZE;
    return c;
}
