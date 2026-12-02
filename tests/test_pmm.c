#include <mm/pmm.h>

#include <lib/assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>

#define TEST_FRAMES 16
#define TEST_BITMAP_BYTES ((TEST_FRAMES + 7) / 8)
#define PMM_ERROR ((size_t)-1)

static uint8_t test_storage[TEST_BITMAP_BYTES];
static struct bitmap test_bitmap;
static struct page test_pages[TEST_FRAMES];

static void test_reset(void) {
    pmm_init_impl(
        &test_bitmap,
        test_storage,
        test_pages,
        TEST_FRAMES
    );
}

static void test_make_free(size_t pfn) {
    bitmap_clear(&test_bitmap, pfn);

    test_pages[pfn].flags = PAGE_FREE;
    test_pages[pfn].ref_count = 0;
}

static void test_make_allocated(size_t pfn, uint32_t ref_count) {
    bitmap_set(&test_bitmap, pfn);

    test_pages[pfn].flags = PAGE_ALLOCATED;
    test_pages[pfn].ref_count = ref_count;
}

static void test_assert_consistent(void) {
    for (size_t i = 0; i < TEST_FRAMES; i++) {
        uint32_t flags = test_pages[i].flags;

        ASSERT(
            !((flags & PAGE_RESERVED) && (flags & PAGE_FREE))
        );

        ASSERT(
            !((flags & PAGE_ALLOCATED) && (flags & PAGE_FREE))
        );

        ASSERT(
            !((flags & PAGE_RESERVED) && (flags & PAGE_ALLOCATED))
        );

        if (flags & PAGE_FREE) {
            ASSERT(!bitmap_test(&test_bitmap, i));
            ASSERT(test_pages[i].ref_count == 0);
        } else {
            ASSERT(bitmap_test(&test_bitmap, i));
        }

        if (flags & PAGE_RESERVED)
            ASSERT(test_pages[i].ref_count == 0);

        if (flags & PAGE_ALLOCATED)
            ASSERT(test_pages[i].ref_count > 0);
    }
}

/* Initialization */

static void test_pmm_init(void) {
    test_reset();

    ASSERT(test_bitmap.bits == TEST_FRAMES);
    ASSERT(bitmap_count_clear(&test_bitmap) == 0);

    for (size_t i = 0; i < TEST_FRAMES; i++) {
        ASSERT(test_pages[i].flags == PAGE_RESERVED);
        ASSERT(test_pages[i].ref_count == 0);
        ASSERT(bitmap_test(&test_bitmap, i));
    }

    test_assert_consistent();
}

/* Page counters */

static void test_pmm_free_pages(void) {
    test_reset();

    ASSERT(pmm_free_pages_impl(&test_bitmap) == 0);

    test_make_free(2);
    test_make_free(5);
    test_make_free(9);

    ASSERT(pmm_free_pages_impl(&test_bitmap) == 3);
}

static void test_pmm_total_pages(void) {
    test_reset();

    ASSERT(pmm_total_pages_impl(&test_bitmap) == TEST_FRAMES);
}

/* Page allocation */

static void test_pmm_alloc_page(void) {
    test_reset();

    ASSERT(
        pmm_alloc_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES
        ) == PMM_ERROR
    );

    test_make_free(3);
    test_make_free(7);
    test_make_free(11);

    size_t pfn = pmm_alloc_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES
    );

    ASSERT(pfn == 3);
    ASSERT(bitmap_test(&test_bitmap, 3));
    ASSERT(test_pages[3].flags == PAGE_ALLOCATED);
    ASSERT(test_pages[3].ref_count == 1);

    pfn = pmm_alloc_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES
    );

    ASSERT(pfn == 7);
    ASSERT(test_pages[7].flags == PAGE_ALLOCATED);

    pfn = pmm_alloc_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES
    );

    ASSERT(pfn == 11);
    ASSERT(test_pages[11].flags == PAGE_ALLOCATED);

    ASSERT(pmm_free_pages_impl(&test_bitmap) == 0);

    ASSERT(
        pmm_alloc_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES
        ) == PMM_ERROR
    );

    test_assert_consistent();
}

static void test_pmm_alloc_invalid_arguments(void) {
    test_reset();

    ASSERT(
        pmm_alloc_page_impl(
            NULL,
            test_pages,
            TEST_FRAMES
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_alloc_page_impl(
            &test_bitmap,
            NULL,
            TEST_FRAMES
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_alloc_page_impl(
            &test_bitmap,
            test_pages,
            0
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_alloc_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES + 1
        ) == PMM_ERROR
    );
}

static void test_pmm_alloc_inconsistent_state(void) {
    test_reset();

    bitmap_clear(&test_bitmap, 4);

    /* Bitmap says FREE, but page flags say RESERVED. */
    ASSERT(
        pmm_alloc_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES
        ) == PMM_ERROR
    );

    ASSERT(!bitmap_test(&test_bitmap, 4));
    ASSERT(test_pages[4].flags == PAGE_RESERVED);
}

/* Page deallocation */

static void test_pmm_free_page(void) {
    test_reset();

    test_make_allocated(5, 1);

    size_t pfn = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        &test_pages[5]
    );

    ASSERT(pfn == 5);
    ASSERT(test_pages[5].flags == PAGE_FREE);
    ASSERT(test_pages[5].ref_count == 0);
    ASSERT(!bitmap_test(&test_bitmap, 5));

    ASSERT(pmm_free_pages_impl(&test_bitmap) == 1);

    test_assert_consistent();
}

static void test_pmm_free_page_ref_count(void) {
    test_reset();

    test_make_allocated(5, 3);

    size_t pfn = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        &test_pages[5]
    );

    ASSERT(pfn == 5);
    ASSERT(test_pages[5].flags == PAGE_ALLOCATED);
    ASSERT(test_pages[5].ref_count == 2);
    ASSERT(bitmap_test(&test_bitmap, 5));

    pfn = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        &test_pages[5]
    );

    ASSERT(pfn == 5);
    ASSERT(test_pages[5].ref_count == 1);
    ASSERT(bitmap_test(&test_bitmap, 5));

    pfn = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        &test_pages[5]
    );

    ASSERT(pfn == 5);
    ASSERT(test_pages[5].flags == PAGE_FREE);
    ASSERT(test_pages[5].ref_count == 0);
    ASSERT(!bitmap_test(&test_bitmap, 5));

    test_assert_consistent();
}

static void test_pmm_free_reserved_page(void) {
    test_reset();

    ASSERT(
        pmm_free_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            &test_pages[3]
        ) == PMM_ERROR
    );

    ASSERT(test_pages[3].flags == PAGE_RESERVED);
    ASSERT(bitmap_test(&test_bitmap, 3));
}

static void test_pmm_free_null_page(void) {
    test_reset();

    ASSERT(
        pmm_free_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            NULL
        ) == PMM_ERROR
    );
}

static void test_pmm_free_invalid_pointer(void) {
    test_reset();

    struct page *invalid_page =
        (struct page *)((uintptr_t)&test_pages[5] + 1);

    ASSERT(
        pmm_free_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            invalid_page
        ) == PMM_ERROR
    );

    ASSERT(bitmap_count_clear(&test_bitmap) == 0);
}

static void test_pmm_free_out_of_range_pointer(void) {
    test_reset();

    ASSERT(
        pmm_free_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            &test_pages[TEST_FRAMES]
        ) == PMM_ERROR
    );
}

static void test_pmm_free_unallocated_page(void) {
    test_reset();

    test_pages[4].flags = PAGE_FREE;

    ASSERT(
        pmm_free_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            &test_pages[4]
        ) == PMM_ERROR
    );
}

static void test_pmm_free_zero_ref_count(void) {
    test_reset();

    test_make_allocated(4, 0);

    ASSERT(
        pmm_free_page_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            &test_pages[4]
        ) == PMM_ERROR
    );

    ASSERT(test_pages[4].flags == PAGE_ALLOCATED);
    ASSERT(bitmap_test(&test_bitmap, 4));
}

/* Release region */

static void test_pmm_release_region(void) {
    test_reset();

    size_t released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        2 * PAGE_SIZE,
        3 * PAGE_SIZE
    );

    ASSERT(released == 3);
    ASSERT(pmm_free_pages_impl(&test_bitmap) == 3);

    for (size_t i = 2; i <= 4; i++) {
        ASSERT(test_pages[i].flags == PAGE_FREE);
        ASSERT(test_pages[i].ref_count == 0);
        ASSERT(!bitmap_test(&test_bitmap, i));
    }

    ASSERT(test_pages[1].flags == PAGE_RESERVED);
    ASSERT(test_pages[5].flags == PAGE_RESERVED);

    test_assert_consistent();
}

static void test_pmm_release_region_unaligned(void) {
    test_reset();

    uint64_t start = 2 * PAGE_SIZE + 100;
    uint64_t size = 4 * PAGE_SIZE;

    size_t released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        start,
        size
    );

    ASSERT(released == 3);

    for (size_t i = 3; i < 6; i++)
        ASSERT(test_pages[i].flags == PAGE_FREE);

    ASSERT(test_pages[2].flags == PAGE_RESERVED);
    ASSERT(test_pages[6].flags == PAGE_RESERVED);

    test_assert_consistent();
}

static void test_pmm_release_region_repeat(void) {
    test_reset();

    size_t released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        4 * PAGE_SIZE,
        2 * PAGE_SIZE
    );

    ASSERT(released == 2);

    released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        4 * PAGE_SIZE,
        2 * PAGE_SIZE
    );

    ASSERT(released == 0);
    ASSERT(pmm_free_pages_impl(&test_bitmap) == 2);
}

static void test_pmm_release_region_skips_allocated(void) {
    test_reset();

    test_make_allocated(4, 1);

    size_t released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        3 * PAGE_SIZE,
        3 * PAGE_SIZE
    );

    ASSERT(released == 2);

    ASSERT(test_pages[3].flags == PAGE_FREE);
    ASSERT(test_pages[4].flags == PAGE_ALLOCATED);
    ASSERT(test_pages[4].ref_count == 1);
    ASSERT(bitmap_test(&test_bitmap, 4));
    ASSERT(test_pages[5].flags == PAGE_FREE);

    test_assert_consistent();
}

static void test_pmm_release_region_outside_managed_memory(void) {
    test_reset();

    size_t released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        TEST_FRAMES * PAGE_SIZE,
        PAGE_SIZE
    );

    ASSERT(released == 0);
    ASSERT(pmm_free_pages_impl(&test_bitmap) == 0);
}

static void test_pmm_release_region_invalid(void) {
    test_reset();

    ASSERT(
        pmm_release_region_impl(
            NULL,
            test_pages,
            TEST_FRAMES,
            0,
            PAGE_SIZE
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_release_region_impl(
            &test_bitmap,
            NULL,
            TEST_FRAMES,
            0,
            PAGE_SIZE
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_release_region_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            0,
            0
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_release_region_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            UINT64_MAX - 10,
            20
        ) == PMM_ERROR
    );
}

/* Reserve region */

static void test_pmm_reserve_region(void) {
    test_reset();

    test_make_free(2);
    test_make_free(3);
    test_make_free(4);

    size_t reserved = pmm_reserve_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        2 * PAGE_SIZE,
        3 * PAGE_SIZE
    );

    ASSERT(reserved == 3);

    for (size_t i = 2; i <= 4; i++) {
        ASSERT(test_pages[i].flags == PAGE_RESERVED);
        ASSERT(test_pages[i].ref_count == 0);
        ASSERT(bitmap_test(&test_bitmap, i));
    }

    ASSERT(pmm_free_pages_impl(&test_bitmap) == 0);

    test_assert_consistent();
}

static void test_pmm_reserve_region_unaligned(void) {
    test_reset();

    test_make_free(2);
    test_make_free(3);
    test_make_free(4);
    test_make_free(5);

    uint64_t start = 2 * PAGE_SIZE + 100;
    uint64_t size = 2 * PAGE_SIZE;

    size_t reserved = pmm_reserve_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        start,
        size
    );

    ASSERT(reserved == 3);

    ASSERT(test_pages[2].flags == PAGE_RESERVED);
    ASSERT(test_pages[3].flags == PAGE_RESERVED);
    ASSERT(test_pages[4].flags == PAGE_RESERVED);
    ASSERT(test_pages[5].flags == PAGE_FREE);

    test_assert_consistent();
}

static void test_pmm_reserve_region_repeat(void) {
    test_reset();

    test_make_free(4);
    test_make_free(5);

    size_t reserved = pmm_reserve_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        4 * PAGE_SIZE,
        2 * PAGE_SIZE
    );

    ASSERT(reserved == 2);

    reserved = pmm_reserve_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        4 * PAGE_SIZE,
        2 * PAGE_SIZE
    );

    ASSERT(reserved == 0);
    ASSERT(pmm_free_pages_impl(&test_bitmap) == 0);
}

static void test_pmm_reserve_region_atomicity(void) {
    test_reset();

    test_make_free(2);
    test_make_free(3);
    test_make_allocated(4, 1);
    test_make_free(5);

    size_t reserved = pmm_reserve_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        2 * PAGE_SIZE,
        4 * PAGE_SIZE
    );

    ASSERT(reserved == PMM_ERROR);

    ASSERT(test_pages[2].flags == PAGE_FREE);
    ASSERT(test_pages[3].flags == PAGE_FREE);
    ASSERT(test_pages[4].flags == PAGE_ALLOCATED);
    ASSERT(test_pages[5].flags == PAGE_FREE);

    ASSERT(!bitmap_test(&test_bitmap, 2));
    ASSERT(!bitmap_test(&test_bitmap, 3));
    ASSERT(bitmap_test(&test_bitmap, 4));
    ASSERT(!bitmap_test(&test_bitmap, 5));

    test_assert_consistent();
}

static void test_pmm_reserve_region_outside_managed_memory(void) {
    test_reset();

    size_t reserved = pmm_reserve_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        TEST_FRAMES * PAGE_SIZE,
        PAGE_SIZE
    );

    ASSERT(reserved == 0);
    ASSERT(pmm_free_pages_impl(&test_bitmap) == 0);
}

static void test_pmm_reserve_region_invalid(void) {
    test_reset();

    ASSERT(
        pmm_reserve_region_impl(
            NULL,
            test_pages,
            TEST_FRAMES,
            0,
            PAGE_SIZE
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_reserve_region_impl(
            &test_bitmap,
            NULL,
            TEST_FRAMES,
            0,
            PAGE_SIZE
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_reserve_region_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            0,
            0
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_reserve_region_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            UINT64_MAX - 10,
            20
        ) == PMM_ERROR
    );
}

/* Mark available memory as free */

static void test_pmm_mark_region_free(void) {
    test_reset();

    size_t released = pmm_mark_region_free_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        2 * PAGE_SIZE,
        3 * PAGE_SIZE
    );

    ASSERT(released == 3);

    for (size_t i = 2; i <= 4; i++) {
        ASSERT(test_pages[i].flags == PAGE_FREE);
        ASSERT(!bitmap_test(&test_bitmap, i));
    }

    test_assert_consistent();
}

static void test_pmm_mark_region_free_unaligned(void) {
    test_reset();

    uint64_t start = 2 * PAGE_SIZE + 100;
    uint64_t size = 4 * PAGE_SIZE;

    size_t released = pmm_mark_region_free_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        start,
        size
    );

    ASSERT(released == 3);

    ASSERT(test_pages[2].flags == PAGE_RESERVED);
    ASSERT(test_pages[3].flags == PAGE_FREE);
    ASSERT(test_pages[4].flags == PAGE_FREE);
    ASSERT(test_pages[5].flags == PAGE_FREE);
    ASSERT(test_pages[6].flags == PAGE_RESERVED);

    test_assert_consistent();
}

static void test_pmm_mark_region_free_repeat(void) {
    test_reset();

    size_t released = pmm_mark_region_free_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        2 * PAGE_SIZE,
        2 * PAGE_SIZE
    );

    ASSERT(released == 2);

    released = pmm_mark_region_free_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        2 * PAGE_SIZE,
        2 * PAGE_SIZE
    );

    ASSERT(released == 0);
    ASSERT(pmm_free_pages_impl(&test_bitmap) == 2);
}

static void test_pmm_mark_region_free_invalid(void) {
    test_reset();

    ASSERT(
        pmm_mark_region_free_impl(
            NULL,
            test_pages,
            TEST_FRAMES,
            0,
            PAGE_SIZE
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_mark_region_free_impl(
            &test_bitmap,
            NULL,
            TEST_FRAMES,
            0,
            PAGE_SIZE
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_mark_region_free_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            0,
            0
        ) == PMM_ERROR
    );

    ASSERT(
        pmm_mark_region_free_impl(
            &test_bitmap,
            test_pages,
            TEST_FRAMES,
            UINT64_MAX - 10,
            20
        ) == PMM_ERROR
    );
}

/* Test runner */

int main(void) {
    int failures_before = get_g_assert_failures();

    printf("\n=== PMM UNIT Tests ===\n");

    test_pmm_init();

    test_pmm_free_pages();
    test_pmm_total_pages();

    test_pmm_alloc_page();
    test_pmm_alloc_invalid_arguments();
    test_pmm_alloc_inconsistent_state();

    test_pmm_free_page();
    test_pmm_free_page_ref_count();
    test_pmm_free_reserved_page();
    test_pmm_free_null_page();
    test_pmm_free_invalid_pointer();
    test_pmm_free_out_of_range_pointer();
    test_pmm_free_unallocated_page();
    test_pmm_free_zero_ref_count();

    test_pmm_release_region();
    test_pmm_release_region_unaligned();
    test_pmm_release_region_repeat();
    test_pmm_release_region_skips_allocated();
    test_pmm_release_region_outside_managed_memory();
    test_pmm_release_region_invalid();

    test_pmm_reserve_region();
    test_pmm_reserve_region_unaligned();
    test_pmm_reserve_region_repeat();
    test_pmm_reserve_region_atomicity();
    test_pmm_reserve_region_outside_managed_memory();
    test_pmm_reserve_region_invalid();

    test_pmm_mark_region_free();
    test_pmm_mark_region_free_unaligned();
    test_pmm_mark_region_free_repeat();
    test_pmm_mark_region_free_invalid();

    int failures_after = get_g_assert_failures();

    if (failures_after == failures_before) {
        printf("\n=== PMM UNIT TESTS PASSED ===\n");
    } else {
        printf("\n=== PMM UNIT TESTS FAILED ===\n");
    }

    return failures_after == failures_before ? 0 : 1;
}