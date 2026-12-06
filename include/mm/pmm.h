#ifndef PMM_H
#define PMM_H

#include <lib/bitmap.h>

/* RAM SIZE 134217728 */
#define RAM_SIZE        (128 * 1024 * 1024)
/* RESERVED MEMORY SIZE 1048576*/
#define RESERVED_MEMORY (1 * 1024 * 1024)

#define PMM_MAX_FRAMES (RAM_SIZE / PAGE_SIZE)

#define PAGE_SIZE       4096
#define PAGE_RESERVED  (1U << 0)  // Physical frame is reserved
#define PAGE_ALLOCATED (1U << 1)  // Physical frame is allocated
#define PAGE_FREE     (1U << 2)  // Physical frame is free

#define PMM_ERROR ((size_t)-1)

struct page {
    uint32_t flags;
    uint32_t ref_count;
};
struct multiboot_info;

void pmm_init_impl(struct bitmap *bitmap, uint8_t *storage, struct page *pages, size_t frames);
size_t pmm_free_pages_impl(struct bitmap *bitmap);
size_t pmm_total_pages_impl(struct bitmap *bitmap);
size_t pmm_alloc_page_impl(struct bitmap *bitmap, struct page *pages, size_t frames);
size_t pmm_free_page_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    struct page *page
);
size_t pmm_release_region_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    uint64_t start,
    uint64_t size
);
size_t pmm_reserve_region_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    uint64_t start,
    uint64_t size
);
size_t pmm_mark_region_free_impl(
    struct bitmap *bitmap,
    struct page *pages,
    size_t frames,
    uint64_t start,
    uint64_t size
);

int pmm_init(
    const struct multiboot_info *mbi,
    uint64_t kernel_start_addr,
    uint64_t kernel_end_addr
);
size_t pmm_free_pages(void);
size_t pmm_total_pages(void);
size_t pmm_alloc_page(void);
size_t pmm_free_page(struct page *page);
size_t pmm_release_region(uint64_t start, uint64_t size);

#endif