#include <mm/pmm.h>
#include <stdint.h>
#include <stdio.h>
#include <assert.h>

void test_pmm_init(void) {
    pmm_init();

    assert(pmm_total_pages() == PMM_MAX_FRAMES);
    assert(pmm_free_pages() == 0);
}

void test_pmm_free_pages(void) {
    pmm_init();

    size_t free_pages = pmm_free_pages();

    assert(free_pages == 0);
}

void test_pmm_total_pages(void) {
    pmm_init();

    size_t total_pages = pmm_total_pages();

    assert(total_pages == PMM_MAX_FRAMES);
}

int main(void) {
    test_pmm_init();
    test_pmm_free_pages();
    test_pmm_total_pages();

    puts("test_pmm: ok");
    return 0;
}