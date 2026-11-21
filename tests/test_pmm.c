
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

static void test_pmm_alloc_page(void) {
    test_reset();

    assert(pmm_alloc_page_impl(&test_bitmap) == TEST_FRAMES);

    bitmap_clear(&test_bitmap, 7);
    test_pages[7].flags = PAGE_FREE;

    assert(pmm_alloc_page_impl(&test_bitmap) == 7);
    assert(pmm_alloc_page_impl(&test_bitmap) == 7);
}

static void test_pmm_free_page(void) {
    test_reset();

    /* Prepare frame 5 as allocated. */
    test_pages[5].flags = PAGE_ALLOCATED;
    test_pages[5].ref_count = 1;

    /* Bitmap is filled during initialization, so frame 5 is marked used. */
    assert(bitmap_count_clear(&test_bitmap) == 0);

    size_t pfn = pmm_free_page_impl(
        &test_bitmap,
        test_pages,
        TEST_FRAMES,
        &test_pages[5]
    );

    assert(pfn == 5);
    assert(!(test_pages[5].flags & PAGE_ALLOCATED));
    assert(test_pages[5].flags & PAGE_FREE);
    assert(test_pages[5].ref_count == 0);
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

    puts("test_pmm: all tests passed");
    return 0;
}
