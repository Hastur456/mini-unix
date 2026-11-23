
#include <mm/pmm.h>

#include <assert.h>
#include <stdint.h>
#include <stdio.h>

/* Small isolated PMM instance for unit tests. */

#define TEST_FRAMES 16
#define TEST_BITMAP_BYTES ((TEST_FRAMES + 7) / 8)

static uint8_t test_storage[TEST_BITMAP_BYTES];
static struct bitmap test_bitmap;
static struct page test_pages[TEST_FRAMES];

/* Helpers */

static void test_reset(void) {
    pmm_init_impl(
        &test_bitmap,
        test_storage,
        test_pages,
        TEST_FRAMES
    );
}

/* Tests */

static void test_pmm_init(void) {
    test_reset();

    assert(test_bitmap.bits == TEST_FRAMES);
    assert(bitmap_count_clear(&test_bitmap) == 0);

    for (size_t i = 0; i < TEST_FRAMES; i++) {
        assert(test_pages[i].flags == PAGE_RESERVED);
        assert(test_pages[i].ref_count == 0);
    }
}

static void test_pmm_free_pages(void) {
    test_reset();

    assert(pmm_free_pages_impl(&test_bitmap) == 0);

    /* Make three frames available for testing. */
    bitmap_clear(&test_bitmap, 2);
    bitmap_clear(&test_bitmap, 5);
    bitmap_clear(&test_bitmap, 9);

    test_pages[2].flags = PAGE_FREE;
    test_pages[5].flags = PAGE_FREE;
    test_pages[9].flags = PAGE_FREE;

    assert(pmm_free_pages_impl(&test_bitmap) == 3);
}

static void test_pmm_total_pages(void) {
    test_reset();

    assert(pmm_total_pages_impl(&test_bitmap) == TEST_FRAMES);
}

/*
 * pmm_alloc_page tests
 */

static void test_pmm_alloc_page(void) {
    test_reset();

    /* No free frames available. */
    assert(pmm_alloc_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES
    ) == (size_t)-1);

    /* Make frames 3, 7 and 11 available. */
    bitmap_clear(&test_bitmap, 3);
    bitmap_clear(&test_bitmap, 7);
    bitmap_clear(&test_bitmap, 11);

    test_pages[3].flags = PAGE_FREE;
    test_pages[7].flags = PAGE_FREE;
    test_pages[11].flags = PAGE_FREE;

    /* Allocate the first free frame. */
    size_t pfn = pmm_alloc_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES
    );

    assert(pfn == 3);
    assert(bitmap_test(&test_bitmap, 3));
    assert(test_pages[3].flags == PAGE_ALLOCATED);
    assert(test_pages[3].ref_count == 1);

    /* Allocate the next free frame, not the previous one. */
    pfn = pmm_alloc_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES
    );

    assert(pfn == 7);
    assert(bitmap_test(&test_bitmap, 7));
    assert(test_pages[7].flags == PAGE_ALLOCATED);
    assert(test_pages[7].ref_count == 1);

    /* Allocate the last available frame. */
    pfn = pmm_alloc_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES
    );

    assert(pfn == 11);
    assert(bitmap_test(&test_bitmap, 11));
    assert(test_pages[11].flags == PAGE_ALLOCATED);
    assert(test_pages[11].ref_count == 1);

    /* All frames are now unavailable. */
    assert(pmm_free_pages_impl(&test_bitmap) == 0);

    assert(pmm_alloc_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES
    ) == (size_t)-1);
}

/*
 * pmm_free_page tests
 */

static void test_pmm_free_page(void) {
    test_reset();

    /* Prepare frame 5 as allocated. */
    test_pages[5].flags = PAGE_ALLOCATED;
    test_pages[5].ref_count = 1;

    /* Bitmap is filled during initialization. */
    assert(bitmap_count_clear(&test_bitmap) == 0);
    assert(bitmap_test(&test_bitmap, 5));

    size_t pfn = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        &test_pages[5]
    );

    assert(pfn == 5);
    assert(!(test_pages[5].flags & PAGE_ALLOCATED));
    assert(test_pages[5].flags == PAGE_FREE);
    assert(test_pages[5].ref_count == 0);

    assert(!bitmap_test(&test_bitmap, 5));
    assert(bitmap_count_clear(&test_bitmap) == 1);
    assert(pmm_free_pages_impl(&test_bitmap) == 1);
}

static void test_pmm_free_reserved_page(void) {
    test_reset();

    /* Reserved pages must not be released. */
    size_t result = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        &test_pages[3]
    );

    assert(result == (size_t)-1);
    assert(test_pages[3].flags == PAGE_RESERVED);
    assert(bitmap_test(&test_bitmap, 3));
    assert(bitmap_count_clear(&test_bitmap) == 0);
}

static void test_pmm_free_null_page(void) {
    test_reset();

    size_t result = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        NULL
    );

    assert(result == (size_t)-1);
    assert(bitmap_count_clear(&test_bitmap) == 0);
}

static void test_pmm_free_invalid_pointer(void) {
    test_reset();

    struct page invalid_page;

    size_t result = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        &invalid_page
    );

    assert(result == (size_t)-1);
    assert(bitmap_count_clear(&test_bitmap) == 0);
}

static void test_pmm_free_unallocated_page(void) {
    test_reset();

    /* Frame 4 is reserved, not allocated. */
    test_pages[4].flags = PAGE_FREE;

    size_t result = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        &test_pages[4]
    );

    assert(result == (size_t)-1);
    assert(bitmap_count_clear(&test_bitmap) == 0);
}

/*
 * pmm_release_region tests
 */

static void test_pmm_release_region(void) {
    test_reset();

    /*
     * Release the aligned region:
     *
     * [2 * PAGE_SIZE, 5 * PAGE_SIZE)
     *
     * Expected: frames 2, 3 and 4 become FREE.
     */
    size_t released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        2 * PAGE_SIZE,
        3 * PAGE_SIZE
    );

    assert(released == 3);
    assert(pmm_free_pages_impl(&test_bitmap) == 3);

    for (size_t i = 2; i <= 4; i++) {
        assert(test_pages[i].flags == PAGE_FREE);
        assert(test_pages[i].ref_count == 0);
        assert(!bitmap_test(&test_bitmap, i));
    }

    /* Frames outside the released region remain reserved. */
    assert(test_pages[1].flags == PAGE_RESERVED);
    assert(bitmap_test(&test_bitmap, 1));

    assert(test_pages[5].flags == PAGE_RESERVED);
    assert(bitmap_test(&test_bitmap, 5));
}

static void test_pmm_release_region_unaligned(void) {
    test_reset();

    /*
     * start = 2 * PAGE_SIZE + 100
     * end   = 6 * PAGE_SIZE + 100
     *
     * Start is rounded up to frame 3.
     * End is rounded down to frame 6.
     *
     * Expected released frames: 3, 4, 5.
     */
    uintptr_t start = 2 * PAGE_SIZE + 100;
    size_t size = 4 * PAGE_SIZE;

    size_t released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        start,
        size
    );

    assert(released == 3);

    for (size_t i = 3; i < 6; i++) {
        assert(test_pages[i].flags == PAGE_FREE);
        assert(test_pages[i].ref_count == 0);
        assert(!bitmap_test(&test_bitmap, i));
    }

    /* Frames 2 and 6 are outside the fully covered range. */
    assert(test_pages[2].flags == PAGE_RESERVED);
    assert(bitmap_test(&test_bitmap, 2));

    assert(test_pages[6].flags == PAGE_RESERVED);
    assert(bitmap_test(&test_bitmap, 6));
}

static void test_pmm_release_region_skips_non_reserved(void) {
    test_reset();

    /*
     * Simulate frame 4 already being allocated.
     * The region release must not touch it.
     */
    test_pages[4].flags = PAGE_ALLOCATED;
    test_pages[4].ref_count = 1;

    /* Frame 4 remains marked used in bitmap. */
    assert(bitmap_test(&test_bitmap, 4));

    size_t released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        3 * PAGE_SIZE,
        3 * PAGE_SIZE
    );

    /*
     * Frames 3 and 5 released.
     * Frame 4 skipped because it is allocated, not reserved.
     */
    assert(released == 2);

    assert(test_pages[3].flags == PAGE_FREE);
    assert(test_pages[3].ref_count == 0);
    assert(!bitmap_test(&test_bitmap, 3));

    assert(test_pages[4].flags == PAGE_ALLOCATED);
    assert(test_pages[4].ref_count == 1);
    assert(bitmap_test(&test_bitmap, 4));

    assert(test_pages[5].flags == PAGE_FREE);
    assert(test_pages[5].ref_count == 0);
    assert(!bitmap_test(&test_bitmap, 5));

    assert(pmm_free_pages_impl(&test_bitmap) == 2);
}

static void test_pmm_release_region_repeat(void) {
    test_reset();

    /* First call releases the range. */
    size_t released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        4 * PAGE_SIZE,
        2 * PAGE_SIZE
    );

    assert(released == 2);
    assert(pmm_free_pages_impl(&test_bitmap) == 2);

    /* Releasing the same range again must not release it twice. */
    released = pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        4 * PAGE_SIZE,
        2 * PAGE_SIZE
    );

    assert(released == 0);
    assert(pmm_free_pages_impl(&test_bitmap) == 2);
}

static void test_pmm_release_region_invalid(void) {
    test_reset();

    /* NULL bitmap. */
    assert(pmm_release_region_impl(
        NULL,
        test_pages,
        TEST_FRAMES,
        0,
        PAGE_SIZE
    ) == (size_t)-1);

    /* NULL pages. */
    assert(pmm_release_region_impl(
        &test_bitmap,
        NULL,
        TEST_FRAMES,
        0,
        PAGE_SIZE
    ) == (size_t)-1);

    /* Zero-size region. */
    assert(pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        0,
        0
    ) == (size_t)-1);

    /* Overflow in start + size. */
    assert(pmm_release_region_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        UINTPTR_MAX - 10,
        20
    ) == (size_t)-1);

    assert(bitmap_count_clear(&test_bitmap) == 0);
}

/* Test runner */

int main(void) {
    test_pmm_init();
    test_pmm_free_pages();
    test_pmm_total_pages();

    test_pmm_alloc_page();

    test_pmm_free_page();
    test_pmm_free_reserved_page();
    test_pmm_free_null_page();
    test_pmm_free_invalid_pointer();
    test_pmm_free_unallocated_page();

    test_pmm_release_region();
    test_pmm_release_region_unaligned();
    test_pmm_release_region_skips_non_reserved();
    test_pmm_release_region_repeat();
    test_pmm_release_region_invalid();

    puts("test_pmm: all tests passed");
    return 0;
}
