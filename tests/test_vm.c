#include <mm/vm.h>
#include "tests.h"

/* нет в mm/vm.h */
uint32_t vm_flags_to_pte(uint32_t flags);

#define P  PAGE_SIZE
#define VA 0x40000000u
#define RW (VM_READ | VM_WRITE | VM_USER)

/*
 * Если vm_space_create() не инициализирует список регионов, любой обход
 * упадёт. Поэтому фиксируем это ассертом и чиним прямо в тесте,
 * чтобы остальные тесты могли отработать.
 */
static vm_space_t *new_space(void)
{
    vm_space_t *s = vm_space_create();
    ASSERT_RETURN(s, NULL);
    ASSERT(s->regions.next == &s->regions && s->regions.prev == &s->regions);
    if (!s->regions.next)
        INIT_LIST_HEAD(&s->regions);
    return s;
}

/* Регионы отсортированы, не пересекаются, total_size равен их сумме */
static void test_assert_consistent(vm_space_t *s)
{
    vm_region_t *r;
    uint32_t prev_end = s->start;
    size_t total = 0;

    list_for_each_entry(r, &s->regions, list) {
        ASSERT((r->base & (P - 1)) == 0);
        ASSERT(r->base >= prev_end);
        ASSERT(r->base + r->size <= s->end);
        ASSERT(r->state != VM_REGION_FREE);

        prev_end = r->base + r->size;
        total += r->size;
    }

    ASSERT(total == s->total_size);
}

static uint32_t pte_of(vm_space_t *s, uint32_t va)
{
    page_table_t *t = page_table_get(s->directory, va);
    return t ? t->entries[PAGE_TABLE_INDEX(va)] : 0;
}

static vm_region_t *new_region(uint32_t base, size_t size)
{
    vm_region_t *r = kmalloc(sizeof(*r));
    if (!r) return NULL;
    memset(r, 0, sizeof(*r));
    r->base = base;
    r->size = size;
    return r;
}

/* Initialization */

static void test_vm_init_state(void)
{
    for (int i = KERNEL_PDE_START; i < PAGE_ENTRIES; i++)
        ASSERT(kernel_page_directory->entries[i] & PAGE_PRESENT);

    size_t before = test_count_free_pages();
    ASSERT(vm_init() == VM_SUCCESS);            /* повторно: без выделений */
    ASSERT(test_count_free_pages() == before);
}

static void test_vm_flags(void)
{
    ASSERT(vm_flags_to_pte(0) == PAGE_PRESENT);
    ASSERT(vm_flags_to_pte(VM_READ) == PAGE_PRESENT);
    ASSERT(vm_flags_to_pte(VM_WRITE) == (PAGE_PRESENT | PAGE_WRITABLE));
    ASSERT(vm_flags_to_pte(VM_USER) == (PAGE_PRESENT | PAGE_USER));
    ASSERT(vm_flags_to_pte(RW) ==
           (PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER));
}

/* Address space */

static void test_vm_space_create_state(void)
{
    vm_space_t *s = new_space();
    ASSERT_RETURN(s, );

    ASSERT(s->start == 0x00400000);
    ASSERT(s->end == 0xC0000000);
    ASSERT(s->total_size == 0);
    ASSERT_RETURN(s->directory, );
    for (int i = 0; i < KERNEL_PDE_START; i++)
        ASSERT(s->directory->entries[i] == 0);
    for (int i = KERNEL_PDE_START; i < PAGE_ENTRIES; i++)
        ASSERT((s->directory->entries[i] & PAGE_FRAME_MASK) ==
               (kernel_page_directory->entries[i] & PAGE_FRAME_MASK));

    vm_space_destroy(s);
    vm_space_destroy(NULL);
}

/* Regions */

static void test_vm_regions(void)
{
    vm_space_t *s = new_space();
    ASSERT_RETURN(s, );

    vm_region_t *r1 = new_region(VA + 2 * P, P);
    vm_region_t *r0 = new_region(VA, P);
    vm_region_t *ov = new_region(VA + 2 * P, 2 * P);
    vm_region_t *low = new_region(0x1000, P);
    vm_region_t *high = new_region(0xC0000000u - P, 2 * P);
    vm_region_t *empty = new_region(VA + 8 * P, 0);
    ASSERT_RETURN(r0 && r1 && ov && low && high && empty, );

    ASSERT(vm_region_insert(s, r1) == VM_SUCCESS);
    ASSERT(vm_region_insert(s, r0) == VM_SUCCESS);
    ASSERT(s->regions.next == &r0->list);       /* отсортированы */
    ASSERT(r0->list.next == &r1->list);
    ASSERT(s->total_size == 2 * P);
    test_assert_consistent(s);
    ASSERT(r0->state == VM_REGION_ALLOCATED);

    ASSERT(vm_region_insert(s, ov) == VM_ALREADY_MAPPED);
    ASSERT(vm_region_insert(s, low) == VM_INVALID);
    ASSERT(vm_region_insert(s, high) == VM_INVALID);
    ASSERT(vm_region_insert(s, empty) == VM_INVALID);
    ASSERT(vm_region_insert(NULL, ov) == VM_INVALID);
    ASSERT(vm_region_insert(s, NULL) == VM_INVALID);

    ASSERT(vm_region_find(s, VA) == r0);
    ASSERT(vm_region_find(s, VA + P - 1) == r0);
    ASSERT(vm_region_find(s, VA + P) == NULL);
    ASSERT(vm_region_find(NULL, VA) == NULL);
    ASSERT(vm_address_in_region(s, VA + 2 * P) == 1);
    ASSERT(vm_address_in_region(s, VA + 3 * P) == 0);

    ASSERT(vm_region_remove(s, ov) == VM_NOT_MAPPED);   /* не в списке */
    ASSERT(vm_region_remove(s, r0) == VM_SUCCESS);
    ASSERT(r0->state == VM_REGION_FREE);
    ASSERT(s->total_size == P);
    ASSERT(vm_region_find(s, VA) == NULL);

    test_assert_consistent(s);

    kfree(r0); kfree(ov); kfree(low); kfree(high); kfree(empty);
    vm_space_destroy(s);                        /* освободит r1 */
}

static void test_vm_find_free(void)
{
    vm_space_t *s = new_space();
    ASSERT_RETURN(s, );
    uint32_t va = 0;

    ASSERT(vm_region_find_free(s, P, &va) == VM_SUCCESS && va == s->start);
    ASSERT(vm_region_find_free(s, 0, &va) == VM_INVALID);
    ASSERT(vm_region_find_free(s, P, NULL) == VM_INVALID);
    ASSERT(vm_region_find_free(s, s->end - s->start + 1, &va) == VM_NO_MEMORY);

    /* дыра ровно в одну страницу между двумя регионами */
    vm_region_t *a = new_region(s->start, P);
    vm_region_t *b = new_region(s->start + 2 * P, P);
    ASSERT_RETURN(a && b, );
    ASSERT(vm_region_insert(s, a) == VM_SUCCESS);
    ASSERT(vm_region_insert(s, b) == VM_SUCCESS);

    ASSERT(vm_region_find_free(s, 1, &va) == VM_SUCCESS);
    ASSERT(va == s->start + P);
    ASSERT(vm_region_find_free(s, 2 * P, &va) == VM_SUCCESS);
    ASSERT(va == s->start + 3 * P);

    test_assert_consistent(s);
    vm_space_destroy(s);
}

/* Allocation */

static void test_vm_alloc_free(void)
{
    vm_space_t *s = new_space();
    ASSERT_RETURN(s, );

    uint8_t *p = vm_alloc(s, P + 1, RW);
    ASSERT_RETURN(p, );
    uint32_t base = (uint32_t)p;

    ASSERT(s->total_size == 2 * P);             /* округление */
    vm_region_t *r = vm_region_find(s, base);
    ASSERT_RETURN(r, );
    ASSERT(r->state == VM_REGION_MAPPED);
    ASSERT(r->size == 2 * P);

    for (uint32_t off = 0; off < 2 * P; off += P) {
        uint32_t pa = 0;
        ASSERT_RETURN(vm_address_translate(s, base + off, &pa) == 0, );
        ASSERT((pte_of(s, base + off) & 7) ==
               (PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER));
        uint8_t *kv = PHYS_TO_VIRT(pa);
        for (int i = 0; i < P; i++)             /* страницы обнулены */
            ASSERT_RETURN(kv[i] == 0, );
    }

    uint8_t *q = vm_alloc(s, P, VM_READ | VM_USER);
    ASSERT(q == p + 2 * P);
    ASSERT((pte_of(s, (uint32_t)q) & PAGE_WRITABLE) == 0);

    ASSERT(vm_free(s, p) == VM_SUCCESS);
    ASSERT(!vm_address_is_mapped(s, base));
    ASSERT(!vm_address_is_mapped(s, base + P));
    ASSERT(vm_address_is_mapped(s, (uint32_t)q));
    ASSERT(vm_free(s, p) == VM_NOT_MAPPED);     /* double free */
    ASSERT(vm_alloc(s, P, RW) == p);            /* адрес переиспользован */

    ASSERT(vm_alloc(s, 0, RW) == NULL);
    ASSERT(vm_alloc(NULL, P, RW) == NULL);
    ASSERT(vm_alloc(s, (size_t)-1, RW) == NULL);
    ASSERT(vm_free(s, NULL) == VM_ERROR);
    ASSERT(vm_free(NULL, p) == VM_ERROR);

    test_assert_consistent(s);
    vm_space_destroy(s);
}

/* Аллокатор фреймов, который отказывает после frames_left выделений */
static int frames_left;

static size_t test_failing_alloc(void)
{
    if (frames_left == 0)
        return PMM_ERROR;

    frames_left--;
    return pmm_alloc_page();
}

static void test_vm_alloc_oom_rollback(void)
{
    size_t before = test_count_free_pages();
    vm_space_t *s = new_space();
    ASSERT_RETURN(s, );

    /* отказ на первой странице и посреди региона */
    for (int limit = 0; limit <= 3; limit += 3) {
        frames_left = limit;
        ASSERT(vm_alloc_impl(s, 8 * P, RW, test_failing_alloc) == NULL);
        ASSERT(s->total_size == 0);

        for (uint32_t i = 0; i < 8; i++)
            ASSERT(!vm_address_is_mapped(s, s->start + i * P));

        test_assert_consistent(s);
    }

    vm_space_destroy(s);
    ASSERT(test_count_free_pages() == before);
}

/* Mapping */

static void test_vm_map_unmap(void)
{
    vm_space_t *s = new_space();
    ASSERT_RETURN(s, );
    uint32_t pa = 0;

    ASSERT(vm_region_map(s, VA + 1, 0x1000, P, RW) == VM_INVALID);
    ASSERT(vm_region_map(s, VA, 0x1000, P + 1, RW) == VM_INVALID);
    ASSERT(vm_region_map(s, VA, 0x1000, 0, RW) == VM_INVALID);
    ASSERT(vm_region_map(s, 0x1000, 0x1000, P, RW) == VM_INVALID);
    ASSERT(vm_region_map(NULL, VA, 0x1000, P, RW) == VM_INVALID);
    ASSERT(vm_region_unmap(s, VA + 1, P, false) == VM_INVALID);
    ASSERT(vm_region_unmap(s, VA, 0, false) == VM_INVALID);

    ASSERT(vm_region_map(s, VA, 0x00200000, 3 * P, RW) == VM_SUCCESS);
    ASSERT(vm_address_translate(s, VA + 2 * P + 5, &pa) == 0);
    ASSERT(pa == 0x00202005);
    ASSERT(vm_address_translate(NULL, VA, &pa) == VM_INVALID);

    /* флаги VM_* должны переводиться в PTE, как в vm_alloc */
    ASSERT((pte_of(s, VA) & 7) ==
           (PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER));

    ASSERT(vm_region_unmap(s, VA, 3 * P, false) == VM_SUCCESS);
    ASSERT(!vm_address_is_mapped(s, VA));
    ASSERT(vm_region_unmap(s, VA, 3 * P, false) == VM_SUCCESS);

    /* частичный конфликт не должен оставлять половину маппинга */
    ASSERT(vm_region_map(s, VA + P, 0x00300000, P, RW) == VM_SUCCESS);
    ASSERT(vm_region_map(s, VA, 0x00200000, 3 * P, RW) != VM_SUCCESS);
    ASSERT(!vm_address_is_mapped(s, VA));
    vm_region_unmap(s, VA, 3 * P, false);

    vm_space_destroy(s);
}

/* Context */

static void test_vm_switch(void)
{
    vm_space_t *s = new_space();
    ASSERT_RETURN(s, );

    ASSERT(vm_space_switch(NULL) == VM_ERROR);

    /*
     * В новом space нет identity-маппинга, а ядро и стек живут там:
     * без копирования PDE 0..3 здесь будет triple fault.
     */
    for (int i = 0; i < 4; i++)
        s->directory->entries[i] = kernel_page_directory->entries[i];

    ASSERT(vm_space_switch(s) == VM_SUCCESS);
    page_directory_t *cur = page_directory_current();
    page_directory_load(kernel_page_directory);
    ASSERT(cur == s->directory);

    for (int i = 0; i < 4; i++)     /* иначе destroy примет их за таблицы */
        s->directory->entries[i] = 0;

    vm_space_destroy(s);
}

static void test_vm_current(void)
{
    process_t *proc = process_current();
    ASSERT(vm_space_current() == (proc ? proc->vm_space : NULL));
}

/* Leaks */

static void test_vm_no_leaks(void)
{
    size_t before = test_count_free_pages();

    for (int i = 0; i < 16; i++) {
        vm_space_t *s = new_space();
        ASSERT_RETURN(s, );
        ASSERT(vm_alloc(s, 8 * P, RW) != NULL);
        vm_space_destroy(s);
    }

    ASSERT(test_count_free_pages() == before);
}

/* Test runner */

int main(void)
{
    int failures_before = g_assert_failures;

    ASSERT_RETURN(paging_init() == 0, 1);
    heap_init((void *)HEAP_START, HEAP_SIZE);
    ASSERT_RETURN(vm_init() == VM_SUCCESS, 1);

    printf("\n=== VM TESTS ===\n");

    RUN_TEST(test_vm_init_state);
    RUN_TEST(test_vm_flags);

    RUN_TEST(test_vm_space_create_state);

    RUN_TEST(test_vm_regions);
    RUN_TEST(test_vm_find_free);

    RUN_TEST(test_vm_alloc_free);
    RUN_TEST(test_vm_alloc_oom_rollback);

    RUN_TEST(test_vm_map_unmap);

    RUN_TEST(test_vm_switch);
    RUN_TEST(test_vm_current);

    RUN_TEST(test_vm_no_leaks);

    if (g_assert_failures == failures_before) {
        printf("\n=== VM TESTS PASSED ===\n");
        return 0;
    }

    printf("\n=== VM TESTS FAILED ===\n");
    return 1;
}
