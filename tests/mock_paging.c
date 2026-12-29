#include <mm/paging.h>
#include <mm/pmm.h>

/* ---------- pmm ---------- */

#define PAGES 1024

static uint8_t ram[PAGES][4096] __attribute__((aligned(4096)));
static int used[PAGES];

/* Такой PFN, что PFN_TO_VIRT(pfn) указывает в ram (32-битное переполнение) */
static size_t first_pfn(void)
{
    return (uint32_t)((uint32_t)ram - HHDM_OFFSET) >> PAGE_SHIFT;
}

size_t pmm_alloc_page(void)
{
    for (int i = 0; i < PAGES; i++)
        if (!used[i]) {
            used[i] = 1;
            return first_pfn() + i;
        }
    return PMM_ERROR;
}

/* paging.c передаёт сюда PFN, хотя pmm.h объявляет struct page * */
size_t pmm_free_page(struct page *page)
{
    used[(size_t)page - first_pfn()] = 0;
    return 0;
}

/* ---------- Функции paging.c, которые трогают CPU ---------- */

int  paging_is_enabled(void)                { return 1; }
static page_directory_t *loaded;            /* вместо CR3 */

void page_directory_load(page_directory_t *d) { loaded = d; }

page_directory_t *page_directory_current(void)
{
    return loaded ? loaded : kernel_page_directory;
}
void paging_invalidate_page(uint32_t va)    { (void)va; }
void paging_flush_tlb(void)                 { }

size_t mock_used_pages(void)
{
    size_t n = 0;
    for (int i = 0; i < PAGES; i++)
        n += used[i];
    return n;
}

/* ---------- paging_init без CPU ---------- */

int paging_init(void)
{
    if (kernel_page_directory)
        return 0;

    kernel_page_directory = page_directory_create();
    if (!kernel_page_directory)
        return -1;

    uint32_t big = PAGE_PRESENT | PAGE_WRITABLE | PAGE_SIZE_4MB;

    for (uint32_t i = 0; i < 4; i++)                /* identity 16 МБ */
        kernel_page_directory->entries[i] = (i << 22) | big;
    for (uint32_t i = 0; i < HHDM_PDES; i++)        /* HHDM */
        kernel_page_directory->entries[KERNEL_PDE_START + i] = (i << 22) | big;

    return 0;
}