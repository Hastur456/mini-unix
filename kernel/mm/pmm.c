#include <mm/pmm.h>
#include <boot/multiboot.h>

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

size_t pmm_alloc_page_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames
) {
    if (bitmap == NULL || pages == NULL) return (size_t)-1;

    if (bitmap->data == NULL) return (size_t)-1;

    size_t pfn = bitmap_find_first_clear(bitmap);

    if (pfn >= frames || pfn >= bitmap->bits) return (size_t)-1;

    if (pages[pfn].flags & (PAGE_RESERVED | PAGE_ALLOCATED)) return (size_t)-1;

    bitmap_set(bitmap, pfn);

    pages[pfn].flags &= ~(PAGE_RESERVED | PAGE_FREE);
    pages[pfn].flags |= PAGE_ALLOCATED;
    pages[pfn].ref_count = 1;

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

size_t pmm_release_region_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    uintptr_t start,
    size_t size
) {
    if (bitmap == NULL || pages == NULL || size == 0)
        return (size_t)-1;

    if (bitmap->data == NULL)
        return (size_t)-1;

    if (start > UINTPTR_MAX - size)
        return (size_t)-1;

    uintptr_t end = start + size;

    /* Round start up to the next complete page. */
    size_t first_pfn = start / PAGE_SIZE;

    if (start % PAGE_SIZE != 0)
        first_pfn++;

    /* Round end down. End is exclusive. */
    size_t last_pfn = end / PAGE_SIZE;

    if (first_pfn >= last_pfn)
        return (size_t)-1;

    if (first_pfn >= frames || first_pfn >= bitmap->bits)
        return (size_t)-1;

    if (last_pfn > frames)
        last_pfn = frames;

    if (last_pfn > bitmap->bits)
        last_pfn = bitmap->bits;

    size_t released = 0;

    for (size_t pfn = first_pfn; pfn < last_pfn; pfn++) {
        if (!(pages[pfn].flags & PAGE_RESERVED))
            continue;

        if (pages[pfn].flags & PAGE_ALLOCATED)
            continue;

        bitmap_clear(bitmap, pfn);

        pages[pfn].flags &= ~(PAGE_RESERVED | PAGE_FREE);
        pages[pfn].flags |= PAGE_FREE;
        pages[pfn].ref_count = 0;

        released++;
    }

    return released;
}

size_t pmm_reserve_region_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    uintptr_t start,
    size_t size
) {
    if (bitmap == NULL || pages == NULL || size == 0)
        return (size_t)-1;

    if (bitmap->data == NULL)
        return (size_t)-1;

    if (start > UINTPTR_MAX - size)
        return (size_t)-1;

    uintptr_t end = start + size;

    /* Round start down to the previous page boundary. */
    size_t first_pfn = start / PAGE_SIZE;

    /* Round end up to include the partially covered page. */
    size_t last_pfn = end / PAGE_SIZE;

    if (end % PAGE_SIZE != 0)
        last_pfn++;

    if (first_pfn >= last_pfn)
        return 0;

    if (first_pfn >= frames || first_pfn >= bitmap->bits)
        return 0;

    if (last_pfn > frames)
        last_pfn = frames;

    if (last_pfn > bitmap->bits)
        last_pfn = bitmap->bits;

    size_t reserved = 0;

    for (size_t pfn = first_pfn; pfn < last_pfn; pfn++) {
        if (pages[pfn].flags & PAGE_RESERVED)
            continue;

        if (pages[pfn].flags & PAGE_ALLOCATED)
            continue;

        bitmap_set(bitmap, pfn);

        pages[pfn].flags &= ~PAGE_FREE;
        pages[pfn].flags |= PAGE_RESERVED;

        pages[pfn].ref_count = 0;

        reserved++;
    }

    return reserved;
}

size_t pmm_mark_region_free_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    uint64_t start,
    uint64_t size
) {
    if (bitmap == NULL || pages == NULL || size == 0)
        return (size_t)-1;

    if (bitmap->data == NULL)
        return (size_t)-1;

    if (start > UINT64_MAX - size)
        return (size_t)-1;

    uint64_t end = start + size;

    /* Align to complete pages. */
    uint64_t first_pfn =
        (start + PAGE_SIZE - 1) / PAGE_SIZE;

    uint64_t last_pfn = end / PAGE_SIZE;

    if (first_pfn >= last_pfn)
        return 0;

    if (first_pfn >= frames || first_pfn >= bitmap->bits)
        return 0;

    if (last_pfn > frames)
        last_pfn = frames;

    if (last_pfn > bitmap->bits)
        last_pfn = bitmap->bits;

    size_t released = 0;

    for (size_t pfn = first_pfn; pfn < last_pfn; pfn++) {
        if (!(pages[pfn].flags & PAGE_RESERVED))
            continue;

        bitmap_clear(bitmap, pfn);

        pages[pfn].flags &= ~PAGE_RESERVED;
        pages[pfn].flags |= PAGE_FREE;
        pages[pfn].ref_count = 0;

        released++;
    }

    return released;
}

size_t pmm_free_pages(void) {
    return pmm_free_pages_impl(&pmm_bitmap);
}

size_t pmm_total_pages(void) {
    return pmm_total_pages_impl(&pmm_bitmap);
}

size_t pmm_alloc_page(void) {
    return pmm_alloc_page_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES
    );
}

size_t pmm_free_page(struct page *page) {
    return pmm_free_page_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        page
    );
}

size_t pmm_release_region(uintptr_t start, size_t size) {
    return pmm_release_region_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        start,
        size
    );
}

static void pmm_mmap_free_callback(
    uint64_t addr,
    uint64_t len,
    uint32_t type
) {
    if (type != MULTIBOOT_MEMORY_AVAILABLE)
        return;

    pmm_mark_region_free_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        addr,
        len
    );
}

static void pmm_mmap_reserve_callback(
    uint64_t addr,
    uint64_t len,
    uint32_t type
) {
    if (type == MULTIBOOT_MEMORY_AVAILABLE)
        return;

    pmm_reserve_region_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        (uintptr_t)addr,
        (size_t)len
    );
}

void pmm_init(const struct multiboot_info *mbi) {
    /* 1. Initialize all physical frames as reserved. */
    pmm_init_impl(
        &pmm_bitmap,
        pmm_storage,
        pages,
        PMM_MAX_FRAMES
    );

    /* 2. Validate Multiboot information. */
    if (mbi == NULL)
        return;

    if (!(mbi->flags & MULTIBOOT_INFO_MEM_MAP))
        return;

    /* 3. Classify available regions as free. */
    multiboot_parse_mmap(mbi, pmm_mmap_free_callback);

    /* 4. Reserve non-available regions. */
    multiboot_parse_mmap(mbi, pmm_mmap_reserve_callback);

    /* 5. Reserve kernel and boot structures. */
    /* TODO: Implement reserve kernel and boot structures */
}