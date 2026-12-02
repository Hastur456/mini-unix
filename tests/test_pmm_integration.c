#include <mm/pmm.h>
#include <lib/assert.h>

#include <stdint.h>
#include <stdio.h>

#define TEST_FRAMES 16
#define TEST_ERROR ((size_t)-1)

static uint8_t storage[(TEST_FRAMES + 7) / 8];
static struct bitmap bitmap;
static struct page pages[TEST_FRAMES];

static void test_reset(void)
{
    pmm_init_impl(
        &bitmap,
        storage,
        pages,
        TEST_FRAMES
    );
}

static void test_region_allocation_lifecycle(void)
{
    test_reset();

    ASSERT(pmm_total_pages_impl(&bitmap) == TEST_FRAMES);
    ASSERT(pmm_free_pages_impl(&bitmap) == 0);

    size_t released = pmm_mark_region_free_impl(
        &bitmap, pages, TEST_FRAMES,
        2 * PAGE_SIZE, 4 * PAGE_SIZE
    );

    ASSERT(released == 4);
    ASSERT(pmm_free_pages_impl(&bitmap) == 4);

    size_t first = pmm_alloc_page_impl(&bitmap, pages, TEST_FRAMES);
    size_t second = pmm_alloc_page_impl(&bitmap, pages, TEST_FRAMES);

    ASSERT(first == 2);
    ASSERT(second == 3);

    ASSERT(pages[2].flags & PAGE_ALLOCATED);
    ASSERT(pages[3].flags & PAGE_ALLOCATED);

    ASSERT(pages[2].ref_count == 1);
    ASSERT(pages[3].ref_count == 1);

    ASSERT(pmm_free_pages_impl(&bitmap) == 2);

    ASSERT(pmm_free_page_impl(
        &bitmap, pages, TEST_FRAMES, &pages[2]
    ) == 2);

    ASSERT(pages[2].flags & PAGE_FREE);
    ASSERT(pages[2].ref_count == 0);

    ASSERT(pmm_free_pages_impl(&bitmap) == 3);

    ASSERT(pmm_free_page_impl(
        &bitmap, pages, TEST_FRAMES, &pages[2]
    ) == TEST_ERROR);
}

static void test_reserve_and_release_lifecycle(void)
{
    test_reset();

    ASSERT(pmm_mark_region_free_impl(
        &bitmap, pages, TEST_FRAMES,
        0, TEST_FRAMES * PAGE_SIZE
    ) == TEST_FRAMES);

    ASSERT(pmm_free_pages_impl(&bitmap) == TEST_FRAMES);

    size_t reserved = pmm_reserve_region_impl(
        &bitmap, pages, TEST_FRAMES,
        4 * PAGE_SIZE, 3 * PAGE_SIZE
    );

    ASSERT(reserved == 3);
    ASSERT(pmm_free_pages_impl(&bitmap) == TEST_FRAMES - 3);

    for (size_t i = 4; i < 7; i++) {
        ASSERT(pages[i].flags & PAGE_RESERVED);
        ASSERT(!(pages[i].flags & PAGE_FREE));
        ASSERT(bitmap_test(&bitmap, i));
    }

    ASSERT(pmm_alloc_page_impl(
        &bitmap, pages, TEST_FRAMES
    ) == 0);

    ASSERT(pmm_release_region_impl(
        &bitmap, pages, TEST_FRAMES,
        4 * PAGE_SIZE, 3 * PAGE_SIZE
    ) == 3);

    ASSERT(pmm_free_pages_impl(&bitmap) == TEST_FRAMES - 1);

    for (size_t i = 4; i < 7; i++) {
        ASSERT(pages[i].flags & PAGE_FREE);
        ASSERT(!(pages[i].flags & PAGE_RESERVED));
        ASSERT(!bitmap_test(&bitmap, i));
    }
}

static void test_allocated_page_cannot_be_reserved(void)
{
    test_reset();

    ASSERT(pmm_mark_region_free_impl(
        &bitmap, pages, TEST_FRAMES,
        0, TEST_FRAMES * PAGE_SIZE
    ) == TEST_FRAMES);

    size_t pfn = pmm_alloc_page_impl(&bitmap, pages, TEST_FRAMES);

    ASSERT(pfn == 0);

    size_t result = pmm_reserve_region_impl(
        &bitmap, pages, TEST_FRAMES,
        0, 2 * PAGE_SIZE
    );

    ASSERT(result == TEST_ERROR);

    ASSERT(pages[0].flags & PAGE_ALLOCATED);
    ASSERT(pages[0].ref_count == 1);
    ASSERT(bitmap_test(&bitmap, 0));

    ASSERT(pages[1].flags & PAGE_FREE);
    ASSERT(!bitmap_test(&bitmap, 1));
}

static void test_reference_count_lifecycle(void)
{
    test_reset();

    ASSERT(pmm_mark_region_free_impl(
        &bitmap, pages, TEST_FRAMES,
        0, PAGE_SIZE
    ) == 1);

    ASSERT(pmm_alloc_page_impl(
        &bitmap, pages, TEST_FRAMES
    ) == 0);

    pages[0].ref_count = 2;

    ASSERT(pmm_free_page_impl(
        &bitmap, pages, TEST_FRAMES, &pages[0]
    ) == 0);

    ASSERT(pages[0].ref_count == 1);
    ASSERT(pages[0].flags & PAGE_ALLOCATED);
    ASSERT(bitmap_test(&bitmap, 0));

    ASSERT(pmm_free_page_impl(
        &bitmap, pages, TEST_FRAMES, &pages[0]
    ) == 0);

    ASSERT(pages[0].ref_count == 0);
    ASSERT(pages[0].flags & PAGE_FREE);
    ASSERT(!bitmap_test(&bitmap, 0));
}

static void test_unaligned_region_boundaries(void)
{
    test_reset();

    size_t released = pmm_mark_region_free_impl(
        &bitmap, pages, TEST_FRAMES,
        PAGE_SIZE + 1, 2 * PAGE_SIZE
    );

    ASSERT(released == 1);

    ASSERT(pages[0].flags & PAGE_RESERVED);
    ASSERT(pages[1].flags & PAGE_RESERVED);
    ASSERT(pages[2].flags & PAGE_FREE);
    ASSERT(pages[3].flags & PAGE_RESERVED);

    ASSERT(pmm_free_pages_impl(&bitmap) == 1);
}

static void test_out_of_range_region(void)
{
    test_reset();

    ASSERT(pmm_mark_region_free_impl(
        &bitmap, pages, TEST_FRAMES,
        TEST_FRAMES * PAGE_SIZE, PAGE_SIZE
    ) == 0);

    ASSERT(pmm_reserve_region_impl(
        &bitmap, pages, TEST_FRAMES,
        TEST_FRAMES * PAGE_SIZE, PAGE_SIZE
    ) == 0);

    ASSERT(pmm_free_pages_impl(&bitmap) == 0);
}

static void test_all_frames_exhaustion(void)
{
    test_reset();

    ASSERT(pmm_mark_region_free_impl(
        &bitmap, pages, TEST_FRAMES,
        0, TEST_FRAMES * PAGE_SIZE
    ) == TEST_FRAMES);

    for (size_t i = 0; i < TEST_FRAMES; i++) {
        ASSERT(pmm_alloc_page_impl(
            &bitmap, pages, TEST_FRAMES
        ) == i);
    }

    ASSERT(pmm_free_pages_impl(&bitmap) == 0);

    ASSERT(pmm_alloc_page_impl(
        &bitmap, pages, TEST_FRAMES
    ) == TEST_ERROR);
}

int main(void)
{
    int failures_before = get_g_assert_failures();

    printf("\n=== PMM Integration Tests ===\n");

    test_region_allocation_lifecycle();
    test_reserve_and_release_lifecycle();
    test_allocated_page_cannot_be_reserved();
    test_reference_count_lifecycle();
    test_unaligned_region_boundaries();
    test_out_of_range_region();
    test_all_frames_exhaustion();

    int failures_after = get_g_assert_failures();

    if (failures_after == failures_before) {
        printf("\n=== PMM INTEGRATION TESTS PASSED ===\n");
    } else {
        printf("\n=== PMM INTEGRATION TESTS FAILED ===\n");
    }

    return failures_after == failures_before ? 0 : 1;
}