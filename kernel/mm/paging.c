#include <mm/paging.h>
#include <mm/pmm.h>
#include <lib/string.h>

page_directory_t *kernel_page_directory = NULL;

#define IDENTITY_PDES 4   /* first 16 МБ: kernel, stack, VGA */

int paging_init(void)
{
    if (paging_is_enabled())
        return 0;

    size_t pfn = pmm_alloc_page();
    if (pfn == PMM_ERROR)
        return -1;

    /* paging is enebled, that writing to PHYSICAL address */
    uint32_t dir_phys = pfn << PAGE_SHIFT;
    page_directory_t *dir = (page_directory_t *)dir_phys;
    memset(dir, 0, sizeof(*dir));

    uint32_t flags = PAGE_PRESENT | PAGE_WRITABLE | PAGE_SIZE_4MB;

    /* identity mapping */
    for (uint32_t i = 0; i < IDENTITY_PDES; i++)
        dir->entries[i] = (i << 22) | flags;

    /* HHDM: 0xC0000000..0xF7FFFFFF -> phys 0..896 MB */
    for (uint32_t i = 0; i < HHDM_PDES; i++)
        dir->entries[KERNEL_PDE_START + i] = (i << 22) | flags;

    dir->entries[0] |= PAGE_USER;   

    /* enable PSE, otherwise the 4MB bit is ignored */
    uint32_t cr4;
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1 << 4);
    __asm__ volatile ("mov %0, %%cr4" : : "r"(cr4));

    __asm__ volatile ("mov %0, %%cr3" : : "r"(dir_phys) : "memory");
    paging_enable();

    kernel_page_directory = PHYS_TO_VIRT(dir_phys);
    return 0;
}

void paging_enable(void)
{
    uint32_t cr0;

    __asm__ volatile (
        "mov %%cr0, %0"
        : "=r"(cr0)
    );

    cr0 |= (1 << 31);

    __asm__ volatile (
        "mov %0, %%cr0"
        :
        : "r"(cr0)
        : "memory"
    );
}

void paging_disable(void)
{
    uint32_t cr0;

    __asm__ volatile (
        "mov %%cr0, %0"
        : "=r"(cr0)
    );

    cr0 &= ~(1 << 31);

    __asm__ volatile (
        "mov %0, %%cr0"
        :
        : "r"(cr0)
        : "memory"
    );
}

int paging_is_enabled(void)
{
    uint32_t cr0;

    __asm__ volatile (
        "mov %%cr0, %0"
        : "=r"(cr0)
    );

    return (cr0 & (1 << 31)) != 0;
}

static inline uintptr_t paging_read_cr3(void) {
    uintptr_t cr3;

    __asm__ volatile (
        "mov %%cr3, %0"
        : "=r"(cr3)
    );

    return cr3 & PAGE_FRAME_MASK;
}

/*
 * Page directory management
 */

page_directory_t *page_directory_create(void)
{
    size_t directory_pfn = pmm_alloc_page();

    if (directory_pfn == PMM_ERROR) return NULL;

    page_directory_t *directory = (page_directory_t *)PFN_TO_VIRT(directory_pfn);

    memset(directory, 0, sizeof(page_directory_t));

    return directory;
}

page_directory_t *page_directory_create_user(void) {
    page_directory_t *directory;

    directory = page_directory_create();

    if (!directory)
        return NULL;

    /*
     * Copy kernel mappings from kernel directory.
     */
    for (size_t i = KERNEL_PDE_START;
         i < PAGE_ENTRIES;
         i++) {

        directory->entries[i] =
            kernel_page_directory->entries[i];
    }

    return directory;
}

void page_directory_destroy(page_directory_t *directory)
{
    if (directory == NULL) return;

    size_t directory_pfn = VIRT_TO_PFN((uint32_t)directory);

    pmm_free_page(directory_pfn);
}

void page_directory_load(page_directory_t *directory) {
    if (!directory) {
        return;
    }

    uintptr_t physical_addr = VIRT_TO_PHYS(directory);

    __asm__ volatile (
        "mov %0, %%cr3"
        :
        : "r"(physical_addr)
        : "memory"
    );
}

page_directory_t *page_directory_current(void) {
    uintptr_t cr3 = paging_read_cr3();

    return (page_directory_t *)(cr3 + HHDM_OFFSET);
}

/*
 * Page table management
 */

page_table_t *page_table_create(void)
{
    size_t table_pfn = pmm_alloc_page();

    if (table_pfn == PMM_ERROR) return NULL;

    page_table_t *table = (page_table_t *)PFN_TO_VIRT(table_pfn);

    memset(table, 0, sizeof(page_table_t));

    return table;
}

void page_table_destroy(page_table_t *table)
{
    if (table == NULL) return;

    size_t table_pfn = VIRT_TO_PFN((uint32_t)table);

    pmm_free_page(table_pfn);
}

int paging_ensure_table(page_directory_t *dir, uint32_t va)
{
    uint32_t idx = PAGE_DIRECTORY_INDEX(va);

    if (dir->entries[idx] & PAGE_PRESENT)
        return page_table_get(dir, va) ? 0 : -1;

    page_table_t *table = page_table_create();
    if (!table)
        return -1;

    uint32_t flags = PAGE_PRESENT | PAGE_WRITABLE;
    if (idx < KERNEL_PDE_START)
        flags |= PAGE_USER;

    dir->entries[idx] = VIRT_TO_PHYS(table) | flags;
    return 0;
}

page_table_t *page_table_get(
    page_directory_t *directory,
    uint32_t virtual_address
) {
    if (directory == NULL) return NULL;

    uint32_t page_dir_index = PAGE_DIRECTORY_INDEX(virtual_address);

    page_table_entry_t entry = directory->entries[page_dir_index];
    
    if (!(entry & PAGE_PRESENT))
        return NULL;

    if (entry & PAGE_SIZE_4MB) 
        return NULL;

    uint32_t physical_address = entry & PAGE_FRAME_MASK;

    return (page_table_t *)(
        physical_address + HHDM_OFFSET
    );
}

/*
 * Page mapping
 */

int page_map(
    page_directory_t *directory,
    uint32_t virtual_address,
    uint32_t physical_address,
    uint32_t flags
) {
    uint32_t directory_idx;
    uint32_t table_idx;

    page_table_t *table;
    page_table_entry_t *entry;

    if (!directory) return -1;

    if ((virtual_address & PAGE_OFFSET_MASK) 
        || (physical_address & PAGE_OFFSET_MASK)) 
        return -1;

    directory_idx = PAGE_DIRECTORY_INDEX(virtual_address);
    table_idx = PAGE_TABLE_INDEX(virtual_address);

    if (!(directory->entries[directory_idx] & PAGE_PRESENT)) {
        table = page_table_create();
        if (!table)
            return -1;

        uint32_t pde_flags = PAGE_PRESENT | PAGE_WRITABLE;
        if (directory_idx < KERNEL_PDE_START)
            pde_flags |= PAGE_USER;

        directory->entries[directory_idx] = VIRT_TO_PHYS(table) | pde_flags;
    }
    else {
        table = page_table_get(directory, virtual_address);
        if (!table)
            return -1;
    }

    entry = &table->entries[table_idx];

    if (*entry & PAGE_PRESENT) 
        return -1;

    *entry = (physical_address & PAGE_FRAME_MASK) | flags | PAGE_PRESENT;

    if (page_directory_current() == directory) 
        paging_invalidate_page(virtual_address);

    return 0;
}

int page_unmap(
    page_directory_t *directory,
    uint32_t virtual_address
) {
    uint32_t directory_idx;
    uint32_t table_idx;

    page_table_t *table;
    page_table_entry_t *entry;

    if (!directory) return -1;

    if (virtual_address & PAGE_OFFSET_MASK) 
        return -1;

    directory_idx = PAGE_DIRECTORY_INDEX(virtual_address);
    table_idx = PAGE_TABLE_INDEX(virtual_address);

    if (!(directory->entries[directory_idx] & PAGE_PRESENT))
        return -1;

    table = page_table_get(directory, virtual_address);

    if (!table) 
        return -1;

    entry = &table->entries[table_idx];

    if (!(*entry & PAGE_PRESENT))
        return -1;

    *entry = 0;

    if (page_directory_current() == directory) 
        paging_invalidate_page(virtual_address);

    return 0;
}

int page_get(
    page_directory_t *directory,
    uint32_t virtual_address,
    uint32_t *physical_address
) {
    uint32_t directory_idx;
    uint32_t table_idx;

    page_table_t *table;
    page_table_entry_t *entry;

    if (!directory || !physical_address)
        return -1;

    directory_idx = PAGE_DIRECTORY_INDEX(virtual_address);
    table_idx = PAGE_TABLE_INDEX(virtual_address);

    if (!(directory->entries[directory_idx] & PAGE_PRESENT))
        return -1;

    table = page_table_get(directory, virtual_address);

    if (!table) 
        return -1;

    entry = &table->entries[table_idx];

    if (!(*entry & PAGE_PRESENT))
        return -1;

    *physical_address = (*entry & PAGE_FRAME_MASK) |
        PAGE_OFFSET(virtual_address);

    return 0;
}

/*
 * TLB management
 */

void paging_invalidate_page(uint32_t virtual_address) {
    __asm__ volatile (
        "invlpg (%0)"
        :
        : "r" (virtual_address)
        : "memory"
    );
}

void paging_flush_tlb(void) {
    uint32_t cr3;

    __asm__ volatile (
        "mov %%cr3, %0"
        : "=r" (cr3)
    );

    __asm__ volatile (
        "mov %0, %%cr3"
        :
        : "r" (cr3)
        : "memory"
    );
}
