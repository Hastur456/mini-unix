#ifndef PAGING_H
#define PAGING_H

#include <stdint.h>
#include <stddef.h>
#include <arch/x86/interrupts.h>

/* Page configuration */

#define HHDM_OFFSET 0xC0000000
#define KERNEL_PDE_START 768
#define HHDM_PDES 224

#define PAGE_SIZE           4096
#define PAGE_SHIFT          12

#define PAGE_ENTRIES        1024
#define PAGE_TABLE_SIZE     (PAGE_ENTRIES * sizeof(uint32_t))

/* Page directory / table flags */

#define PAGE_FAULT_VECTOR 14

#define PAGE_PRESENT        (1 << 0)
#define PAGE_WRITABLE       (1 << 1)
#define PAGE_USER           (1 << 2)
#define PAGE_WRITE_THROUGH  (1 << 3)
#define PAGE_CACHE_DISABLE  (1 << 4)
#define PAGE_ACCESSED       (1 << 5)
#define PAGE_DIRTY          (1 << 6)
#define PAGE_SIZE_4MB       (1 << 7)
#define PAGE_GLOBAL         (1 << 8)

/* Address masks */

#define PAGE_FRAME_MASK     0xFFFFF000
#define PAGE_OFFSET_MASK    0x00000FFF  

#define PHYS_TO_VIRT(addr) \
    ((void *)((uintptr_t)(addr) + HHDM_OFFSET))

#define VIRT_TO_PHYS(addr) \
    ((uintptr_t)(addr) - HHDM_OFFSET)

#define PFN_TO_VIRT(pfn) \
    ((void *)(((uintptr_t)(pfn) << PAGE_SHIFT) + HHDM_OFFSET))

#define VIRT_TO_PFN(addr) \
    ((uintptr_t)(((uintptr_t)(addr) - HHDM_OFFSET) >> PAGE_SHIFT))

/* Virtual address indexes */

#define PAGE_DIRECTORY_INDEX(addr) \
    (((uint32_t)(addr) >> 22) & 0x3FF)

#define PAGE_TABLE_INDEX(addr) \
    (((uint32_t)(addr) >> PAGE_SHIFT) & 0x3FF)

#define PAGE_OFFSET(addr) \
    ((uint32_t)(addr) & PAGE_OFFSET_MASK)

/* Page directory entry */
typedef uint32_t page_directory_entry_t;

/* Page table entry */
typedef uint32_t page_table_entry_t;

/* Page directory */
typedef struct page_directory {
    page_directory_entry_t entries[PAGE_ENTRIES];
} page_directory_t;

/* Page table */
typedef struct page_table {
    page_table_entry_t entries[PAGE_ENTRIES];
} page_table_t;


/*
 * Paging initialization
 */

/* Mapping of kernel page directory */
extern page_directory_t *kernel_page_directory;

/* Initialize paging subsystem */
int paging_init(void);

/* Enable paging (CR0.PG) */
void paging_enable(void);

/* Disable paging (CR0.PG) */
void paging_disable(void);

/* Check whether paging is enabled */
int paging_is_enabled(void);

/*
 * Page directory management
 */

/* Create a new page directory */
page_directory_t *page_directory_create(void);

/* Destroy a page directory */
void page_directory_destroy(page_directory_t *directory);

/* Load page directory into CR3 */
void page_directory_load(page_directory_t *directory);

/* Get currently active page directory */
page_directory_t *page_directory_current(void);

/*
 * Page table management
 */

/* Create a new page table */
page_table_t *page_table_create(void);

/* Destroy a page table */
void page_table_destroy(page_table_t *table);

int paging_ensure_table(page_directory_t *dir, uint32_t va);

/* Get page table from directory */
page_table_t *page_table_get(
    page_directory_t *directory,
    uint32_t virtual_address
);

/*
 * Page mapping
 */

/* Map virtual address to physical address */
int page_map(
    page_directory_t *directory,
    uint32_t virtual_address,
    uint32_t physical_address,
    uint32_t flags
);

/* Unmap virtual address */
int page_unmap(
    page_directory_t *directory,
    uint32_t virtual_address
);

/* Get physical address mapped to virtual address */
int page_get(
    page_directory_t *directory,
    uint32_t virtual_address,
    uint32_t *physical_address
);

/*
 * TLB management
 */

/* Invalidate one TLB entry */
void paging_invalidate_page(uint32_t virtual_address);

/* Flush entire TLB */
void paging_flush_tlb(void);

#endif /* PAGING_H */