#include <mm/pmm.h>
#include <boot/multiboot.h>

#include <stdint.h>
#include <stddef.h>

#define PMM_ERROR ((size_t)-1)

static uint8_t pmm_storage[(PMM_MAX_FRAMES + 7) / 8];
static struct bitmap pmm_bitmap;
static struct page pages[PMM_MAX_FRAMES];

static int pmm_validate(
    const struct bitmap *bitmap,
    const struct page *pages,
    size_t frames
) {
    if (bitmap == NULL || pages == NULL)
        return -1;

    if (bitmap->data == NULL)
        return -1;

    if (frames == 0 || frames > bitmap->bits)
        return -1;

    return 0;
}

static int pmm_managed_end(size_t frames, uint64_t *end) {
    if (end == NULL)
        return -1;

    if (frames > UINT64_MAX / PAGE_SIZE)
        return -1;

    *end = (uint64_t)frames * PAGE_SIZE;

    return 0;
}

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
    if (bitmap == NULL || bitmap->data == NULL)
        return 0;

    return bitmap_count_clear(bitmap);
}

size_t pmm_total_pages_impl(struct bitmap *bitmap) {
    if (bitmap == NULL)
        return 0;

    return bitmap->bits;
}

size_t pmm_alloc_page_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames
) {
    if (pmm_validate(bitmap, pages, frames) != 0)
        return PMM_ERROR;

    size_t pfn = bitmap_find_first_clear(bitmap);

    if (pfn >= frames || pfn >= bitmap->bits)
        return PMM_ERROR;

    if (!(pages[pfn].flags & PAGE_FREE))
        return PMM_ERROR;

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
    if (pmm_validate(bitmap, pages, frames) != 0)
        return PMM_ERROR;

    if (page == NULL)
        return PMM_ERROR;

    if (frames > SIZE_MAX / sizeof(struct page))
        return PMM_ERROR;

    uintptr_t page_addr = (uintptr_t)page;
    uintptr_t pages_addr = (uintptr_t)pages;

    if (page_addr < pages_addr)
        return PMM_ERROR;

    uintptr_t offset = page_addr - pages_addr;
    size_t pages_size = frames * sizeof(struct page);

    if (offset >= pages_size)
        return PMM_ERROR;

    if (offset % sizeof(struct page) != 0)
        return PMM_ERROR;

    size_t pfn = offset / sizeof(struct page);

    if (pages[pfn].flags & PAGE_RESERVED)
        return PMM_ERROR;

    if (!(pages[pfn].flags & PAGE_ALLOCATED))
        return PMM_ERROR;

    if (pages[pfn].ref_count == 0)
        return PMM_ERROR;

    if (pages[pfn].ref_count > 1) {
        pages[pfn].ref_count--;
        return pfn;
    }

    bitmap_clear(bitmap, pfn);

    pages[pfn].flags &= ~PAGE_ALLOCATED;
    pages[pfn].flags |= PAGE_FREE;
    pages[pfn].ref_count = 0;

    return pfn;
}

size_t pmm_mark_region_free_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    uint64_t start,
    uint64_t size
) {
    if (pmm_validate(bitmap, pages, frames) != 0)
        return PMM_ERROR;

    if (size == 0 || start > UINT64_MAX - size)
        return PMM_ERROR;

    uint64_t managed_end;

    if (pmm_managed_end(frames, &managed_end) != 0)
        return PMM_ERROR;

    uint64_t end = start + size;

    if (start >= managed_end)
        return 0;

    if (end > managed_end)
        end = managed_end;

    uint64_t first_pfn = start / PAGE_SIZE;

    if (start % PAGE_SIZE != 0)
        first_pfn++;

    uint64_t last_pfn = end / PAGE_SIZE;

    if (first_pfn >= last_pfn)
        return 0;

    size_t released = 0;

    for (size_t pfn = (size_t)first_pfn;
         pfn < (size_t)last_pfn;
         pfn++) {
        if (!(pages[pfn].flags & PAGE_RESERVED))
            continue;

        if (pages[pfn].flags & PAGE_ALLOCATED)
            continue;

        bitmap_clear(bitmap, pfn);

        pages[pfn].flags &= ~PAGE_RESERVED;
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
    uint64_t start,
    uint64_t size
) {
    if (pmm_validate(bitmap, pages, frames) != 0)
        return PMM_ERROR;

    if (size == 0 || start > UINT64_MAX - size)
        return PMM_ERROR;

    uint64_t managed_end;

    if (pmm_managed_end(frames, &managed_end) != 0)
        return PMM_ERROR;

    uint64_t end = start + size;

    if (start >= managed_end)
        return 0;

    if (end > managed_end)
        end = managed_end;

    uint64_t first_pfn = start / PAGE_SIZE;
    uint64_t last_pfn = end / PAGE_SIZE;

    if (end % PAGE_SIZE != 0)
        last_pfn++;

    if (last_pfn > frames)
        last_pfn = frames;

    if (first_pfn >= last_pfn)
        return 0;

    for (size_t pfn = (size_t)first_pfn;
         pfn < (size_t)last_pfn;
         pfn++) {
        if (pages[pfn].flags & PAGE_ALLOCATED)
            return PMM_ERROR;
    }

    size_t reserved = 0;

    for (size_t pfn = (size_t)first_pfn;
         pfn < (size_t)last_pfn;
         pfn++) {
        if (pages[pfn].flags & PAGE_RESERVED)
            continue;

        bitmap_set(bitmap, pfn);

        pages[pfn].flags &= ~PAGE_FREE;
        pages[pfn].flags |= PAGE_RESERVED;
        pages[pfn].ref_count = 0;

        reserved++;
    }

    return reserved;
}

size_t pmm_release_region_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    uint64_t start,
    uint64_t size
) {
    return pmm_mark_region_free_impl(
        bitmap,
        pages,
        frames,
        start,
        size
    );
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

size_t pmm_release_region(uint64_t start, uint64_t size) {
    return pmm_release_region_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        start,
        size
    );
}

static int pmm_mmap_free_callback(
    uint64_t addr,
    uint64_t len,
    uint32_t type
) {
    if (type != MULTIBOOT_MEMORY_AVAILABLE)
        return 0;

    size_t result = pmm_mark_region_free_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        addr,
        len
    );

    return result == PMM_ERROR ? -1 : 0;
}

static int pmm_mmap_reserve_callback(
    uint64_t addr,
    uint64_t len,
    uint32_t type
) {
    if (type == MULTIBOOT_MEMORY_AVAILABLE)
        return 0;

    size_t result = pmm_reserve_region_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        addr,
        len
    );

    return result == PMM_ERROR ? -1 : 0;
}

int pmm_init(
    const struct multiboot_info *mbi,
    uint64_t kernel_start_addr,
    uint64_t kernel_end_addr
) {
    pmm_init_impl(
        &pmm_bitmap,
        pmm_storage,
        pages,
        PMM_MAX_FRAMES
    );

    if (mbi == NULL)
        return -1;

    if (!(mbi->flags & MULTIBOOT_INFO_MEM_MAP))
        return -1;

    if (multiboot_parse_mmap(
        mbi,
        pmm_mmap_free_callback
    ) != 0)
        return -1;

    if (multiboot_parse_mmap(
        mbi,
        pmm_mmap_reserve_callback
    ) != 0)
        return -1;

    if (kernel_end_addr <= kernel_start_addr)
        return -1;

    size_t result = pmm_reserve_region_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        kernel_start_addr,
        kernel_end_addr - kernel_start_addr
    );

    if (result == PMM_ERROR)
        return -1;

    result = pmm_reserve_region_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        (uintptr_t)mbi,
        sizeof(*mbi)
    );

    if (result == PMM_ERROR)
        return -1;

    result = pmm_reserve_region_impl(
        &pmm_bitmap,
        pages,
        PMM_MAX_FRAMES,
        mbi->mmap_addr,
        mbi->mmap_length
    );

    if (result == PMM_ERROR)
        return -1;

    if (pmm_free_pages() == 0)
        return -1;

    return 0;
}