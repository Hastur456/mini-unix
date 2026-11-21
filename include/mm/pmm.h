#include <lib/bitmap.h>

#define PAGE_SIZE       4096
#define RAM_SIZE        (128 * 1024 * 1024)
#define RESERVED_MEMORY (1 * 1024 * 1024)

#define PMM_MAX_FRAMES (RAM_SIZE / PAGE_SIZE)

void pmm_init(void);

void *pmm_alloc_page(void);
void pmm_free_page(void *page);

size_t pmm_free_pages(void);
size_t pmm_total_pages(void);
