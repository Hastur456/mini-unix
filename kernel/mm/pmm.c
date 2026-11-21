#include <mm/pmm.h>

static uint8_t pmm_storage[(PMM_MAX_FRAMES + 7) / 8];
static struct bitmap pmm_bitmap;
static struct page pages[PMM_MAX_FRAMES];

void pmm_init_impl(
    struct bitmap *bitmap,
    uint8_t *storage,
    struct page *pages,
    size_t frames
) {
    bitmap_init(bitmap, storage, frames);
    bitmap_fill(bitmap);

    for (size_t i = 0; i < frames; i++) {
        pages[i].flags = PAGE_RESERVED;
        pages[i].ref_count = 0;
    }
}

size_t pmm_free_pages_impl(struct bitmap *bitmap) {
    return bitmap_count_clear(bitmap);
}

size_t pmm_total_pages_impl(struct bitmap *bitmap) {
    return bitmap->bits;
}

size_t pmm_alloc_page_impl(struct bitmap *bitmap) {
    size_t pfn = bitmap_find_first_clear(bitmap);

    return pfn;
}

size_t pmm_free_page_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    struct page *page
) {
    if (page == NULL)
        return (size_t)-1;

    uintptr_t page_addr = (uintptr_t)page;
    uintptr_t pages_addr = (uintptr_t)pages;

    if (page_addr < pages_addr)
        return (size_t)-1;

    size_t offset = page_addr - pages_addr;
    size_t pages_size = frames * sizeof(struct page);

    if (offset >= pages_size)
        return (size_t)-1;

    if (offset % sizeof(struct page) != 0)
        return (size_t)-1;

    size_t page_number = offset / sizeof(struct page);

    /* Reserved pages cannot be released. */
    if (pages[page_number].flags & PAGE_RESERVED)
        return (size_t)-1;

    /* Page must currently be allocated. */
    if (!(pages[page_number].flags & PAGE_ALLOCATED))
        return (size_t)-1;

    bitmap_clear(bitmap, page_number);

    pages[page_number].flags &= ~PAGE_ALLOCATED;
    pages[page_number].flags |= PAGE_FREE;
    pages[page_number].ref_count = 0;

    return page_number;
}

void pmm_init(void) {
    pmm_init_impl(
        &pmm_bitmap,
        pmm_storage,
        pages,
        PMM_MAX_FRAMES
    );
}

size_t pmm_free_pages(void) {
    return pmm_free_pages_impl(&pmm_bitmap);
}

size_t pmm_total_pages(void) {
    return pmm_total_pages_impl(&pmm_bitmap);
}

size_t pmm_alloc_page(void) {
    return pmm_alloc_page_impl(&pmm_bitmap);
}

size_t pmm_free_page(struct page *page) {
    return pmm_free_page_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        page
    );
}