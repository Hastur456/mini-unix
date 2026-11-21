#include <mm/pmm.h>

static uint8_t pmm_storage[(PMM_MAX_FRAMES + 7) / 8];
static struct bitmap pmm_bitmap;

void pmm_init(void) {
    bitmap_init(
        &pmm_bitmap,
        pmm_storage,
        PMM_MAX_FRAMES
    );

    bitmap_fill(&pmm_bitmap);
}

void *pmm_alloc_page(void);
void pmm_free_page(void *page);

size_t pmm_free_pages(void) {
    return bitmap_count_clear(&pmm_bitmap);
}

size_t pmm_total_pages(void) {    
    return pmm_bitmap.bits;
}
