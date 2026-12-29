#ifndef CONTEXT_H
#define CONTEXT_H

#include <stdint.h>

typedef struct cpu_context {
    uint32_t edi;
    uint32_t esi;
    uint32_t ebx;
    uint32_t ebp;

    uint32_t esp;
    uint32_t eip;

    uint32_t eflags;
} cpu_context_t;

#endif