#ifndef PAGE_FAULT_H
#define PAGE_FAULT_H

#include <arch/x86/interrupts.h>
#include <arch/x86/io.h>

void page_fault_handler(struct interrupt_frame* frame);
void page_fault_init(void);

#endif