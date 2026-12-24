#include <mm/page_fault.h>
#include <lib/panic.h>

#define PAGE_FAULT_VECTOR 14

#define PF_PRESENT  (1 << 0)
#define PF_WRITE    (1 << 1)
#define PF_USER     (1 << 2)
#define PF_RESERVED (1 << 3)
#define PF_FETCH    (1 << 4)

/*
* Page Fault handler 
*/

void page_fault_handler(struct interrupt_frame *frame) {
    uint32_t fault_address;
    uint32_t error;

    __asm__ volatile (
        "mov %%cr2, %0"
        : "=r"(fault_address)
    );

    error = frame->error_code;

    kprintf("\n[PAGE FAULT]\n");
    kprintf("Address: 0x%08x\n", fault_address);
    kprintf("EIP:     0x%08x\n", frame->eip);
    kprintf("Error:   0x%08x\n", error);

    kprintf("Type: %s\n",
        (error & PF_PRESENT)
            ? "Protection violation"
            : "Page not present"
    );

    kprintf("Access: %s\n",
        (error & PF_WRITE)
            ? "Write"
            : "Read"
    );

    kprintf("Mode: %s\n",
        (error & PF_USER)
            ? "User"
            : "Kernel"
    );

    if (error & PF_RESERVED) {
        kprintf("Reserved bit violation\n");
    }

    if (error & PF_FETCH) {
        kprintf("Instruction fetch\n");
    }

    panic("Page fault", __FILE__, __LINE__, "page_fault_handler");
}

void page_fault_init(void) {
    interrupt_register_handler(
        PAGE_FAULT_VECTOR,
        page_fault_handler
    );
}

