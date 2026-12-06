#include <mm/paging.h>
#include <mm/pmm.h>
#include <lib/string.h>

int paging_init(void);

page_directory_t *page_directory_create(void)
{
    size_t directory_pfn = pmm_alloc_page();

    if (directory_pfn == PMM_ERROR) return NULL;

    page_directory_t *directory = (page_directory_t *)PFN_TO_VIRT(directory_pfn);

    memset(directory, 0, sizeof(page_directory_t));

    return directory;
}

void page_directory_destroy(page_directory_t *directory)
{
    if (directory == NULL) return;

    size_t directory_pfn = VIRT_TO_PFN((uint32_t)directory);

    pmm_free_page(directory_pfn);
}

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
