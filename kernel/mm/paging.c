#include <mm/paging.h>
#include <mm/pmm.h>
#include <lib/string.h>

page_directory_t *kernel_page_directory = NULL;

int paging_init(void);
void paging_enable(void);
void paging_disable(void);
int paging_is_enabled(void);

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
