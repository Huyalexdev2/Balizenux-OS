#ifndef BALIZENUX_IRQ_H
#define BALIZENUX_IRQ_H

#include <stdint.h>
#include "idt.h"

void irq_init(void);
void irq_handler(struct interrupt_frame *frame);
uint64_t timer_get_ticks(void);
void timer_sleep_ticks(uint64_t wait_ticks);
int kbd_has_char(void);
char kbd_getchar(void);

#endif
