
#ifndef VM_H
#define VM_H

#include <stdint.h>
#include <stddef.h>
#include <mm/heap.h>
#include <mm/paging.h>
#include <lib/string.h>
#include <stdbool.h>
#include <proc/process.h>
#include <lib/list.h>
#include <mm/pmm.h>

/*
 * Virtual Memory Manager
 */

/* Virtual memory region flags */
#define VM_READ        (1 << 0)
#define VM_WRITE       (1 << 1)
#define VM_EXEC        (1 << 2)
#define VM_USER        (1 << 3)
#define VM_KERNEL      (1 << 4)
#define VM_SHARED      (1 << 5)
#define VM_PRIVATE     (1 << 6)

/* Virtual memory region states */
#define VM_REGION_FREE       0
#define VM_REGION_ALLOCATED  1
#define VM_REGION_MAPPED     2

/* Virtual memory errors */
#define VM_SUCCESS       0
#define VM_ERROR        -1
#define VM_INVALID      -2
#define VM_NO_MEMORY    -3
#define VM_ALREADY_MAPPED -4
#define VM_NOT_MAPPED   -5

/*
 * Virtual memory region
 *
 * Represents a continuous virtual address range.
 */
typedef struct vm_region {
    uint32_t base;
    size_t size;

    uint32_t flags;
    uint32_t state;

    struct list_head list;
} vm_region_t;

/*
 * Virtual address space
 *
 * Represents the virtual memory of a process.
 */
typedef struct vm_space {
    uint32_t start;
    uint32_t end;

    size_t total_size;

    struct page_directory *directory;

    struct list_head regions;
} vm_space_t;

typedef size_t (*vm_frame_alloc_t)(void);

/*
 * VM initialization
 */

/* Initialize virtual memory manager */
int vm_init(void);

/*
 * Address space management
 */

/* Create a new virtual address space */
vm_space_t *vm_space_create(void);

/* Destroy virtual address space */
void vm_space_destroy(vm_space_t *space);

/* Switch to another address space */
int vm_space_switch(vm_space_t *space);

/* Get currently active address space */
vm_space_t *vm_space_current(void);

/*
 * Virtual memory allocation
 */

/* Allocate virtual memory region */
void *vm_alloc(
    vm_space_t *space,
    size_t size,
    uint32_t flags
);

/* Free virtual memory region */
int vm_free(
    vm_space_t *space,
    void *address
);

/*
 * Virtual memory mapping
 */

/* Map virtual memory to physical memory */
int vm_region_map(
    vm_space_t *space,
    uint32_t virtual_address,
    uint32_t physical_address,
    size_t size,
    uint32_t flags
);

/* Unmap virtual memory region */
int vm_region_unmap(
    vm_space_t *space,
    uint32_t virtual_address,
    size_t size,
    bool free_phys
);

/*
 * Virtual memory access
 */

/* Translate virtual address to physical address */
int vm_address_translate(
    vm_space_t *space,
    uint32_t virtual_address,
    uint32_t *physical_address
);

/* Check whether virtual address is mapped */
int vm_address_is_mapped(
    vm_space_t *space,
    uint32_t virtual_address
);

/*
 * Virtual memory regions
 */

/* Find region containing virtual address */
vm_region_t *vm_region_find(
    vm_space_t *space,
    uint32_t virtual_address
);

/* Check address in space regions of not*/
int vm_address_in_region(
    vm_space_t *space,
    uint32_t virtual_address
);

/* Find free virtual address range */
int vm_region_find_free(
    vm_space_t *space,
    size_t size,
    uint32_t *virtual_address
);

/* Insert virtual memory region */
int vm_region_insert(
    vm_space_t *space,
    vm_region_t *region
);

/* Remove virtual memory region */
int vm_region_remove(
    vm_space_t *space,
    vm_region_t *region
);

#endif /* KERNEL_MM_VM_H */
