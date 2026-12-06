#ifndef BALIZENUX_ABI_X86_64_H
#define BALIZENUX_ABI_X86_64_H

#include <stdint.h>

uint8_t  abi_inb(uint16_t port);
uint16_t abi_inw(uint16_t port);
uint32_t abi_inl(uint16_t port);

void     abi_outb(uint16_t port, uint8_t val);
void     abi_outw(uint16_t port, uint16_t val);
void     abi_outl(uint16_t port, uint32_t val);
void     abi_io_wait(void);

uint64_t abi_rdmsr(uint32_t msr);
void     abi_wrmsr(uint32_t msr, uint64_t val);

uint64_t abi_read_cr0(void);
void     abi_write_cr0(uint64_t val);
uint64_t abi_read_cr2(void);
uint64_t abi_read_cr3(void);
void     abi_write_cr3(uint64_t val);
uint64_t abi_read_cr4(void);
void     abi_write_cr4(uint64_t val);
uint64_t abi_read_rflags(void);

void     abi_cli(void);
void     abi_sti(void);
void     abi_hlt(void);
void     abi_invlpg(uint64_t vaddr);

void     abi_context_switch(uint64_t *old_rsp, uint64_t new_rsp);
void     abi_syscall_raw_entry(void);

#endif
