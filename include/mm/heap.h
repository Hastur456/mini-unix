#ifndef HEAP_H
#define HEAP_H

#include <stddef.h>
#include <stdint.h>

#define HEAP_START 0x00400000
#define HEAP_SIZE  0x00400000

#define BLOCK_MAGIC 0xB10CB10C

void heap_init(void *start, size_t size);

void *kmalloc(size_t size);
void kfree(void *ptr);
void *krealloc(void *ptr, size_t size);
#endif