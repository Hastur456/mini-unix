#ifndef KERNEL_TESTS_H
#define KERNEL_TESTS_H

#include <stddef.h>
#include <lib/assert.h>
#include <mm/paging.h>
#include <mm/pmm.h>

#ifdef NDEBUG
#error "Тесты нужно собирать без NDEBUG: иначе ASSERT ничего не проверяет"
#endif

/*
 * Счётчик из вашего assert.c. get_g_assert_failures() при ненулевом
 * значении ещё и печатает сообщение, поэтому читаем переменную напрямую.
 */
extern int g_assert_failures;

/* Печатает имя теста и OK/FAIL по приросту счётчика ассертов */
#define RUN_TEST(fn)                                                 \
    do {                                                             \
        int before_ = g_assert_failures;                       \
        printf("[ RUN  ] %s\n", #fn);                                \
        fn();                                                        \
        printf("[ %s ] %s\n",                                        \
               g_assert_failures == before_ ? " OK " : "FAIL", \
               #fn);                                                 \
    } while (0)

/*
 * Число свободных страниц: выгребаем весь PMM в список через HHDM,
 * считаем и возвращаем. Все страницы PMM должны лежать ниже 896 МБ.
 */
static inline size_t test_count_free_pages(void)
{
    size_t head = PMM_ERROR;
    size_t count = 0;

    for (;;) {
        size_t pfn = pmm_alloc_page();
        if (pfn == PMM_ERROR)
            break;
        *(size_t *)PFN_TO_VIRT(pfn) = head;
        head = pfn;
        count++;
    }

    while (head != PMM_ERROR) {
        size_t next = *(size_t *)PFN_TO_VIRT(head);
        pmm_free_page(head);
        head = next;
    }

    return count;
}

#endif