#include <mm/paging.h>
#include <stdio.h>
#include "tests.h"

/* нет в mm/paging.h */
page_directory_t *page_directory_create_user(void);

size_t mock_used_pages(void);

#define T_UVA 0x40000000u
#define T_PA  0x00123000u
#define T_KVA 0xC0000000u   /* в main сюда кладётся 4МБ-страница */

static page_directory_t *dir;

static void free_dir(page_directory_t *d)
{
    for (int i = 0; i < KERNEL_PDE_START; i++)
        if (d->entries[i] & PAGE_PRESENT)
            page_table_destroy(page_table_get(d, (uint32_t)i << 22));
    page_directory_destroy(d);
}

static void test_directory_is_empty(void)
{
    for (int i = 0; i < PAGE_ENTRIES; i++)
        ASSERT(dir->entries[i] == 0);
}

static void test_user_directory_copies_kernel_half(void)
{
    page_directory_t *user = page_directory_create_user();
    ASSERT_RETURN(user, );

    for (int i = 0; i < PAGE_ENTRIES; i++)
        ASSERT(user->entries[i] ==
               (i < KERNEL_PDE_START ? 0 : kernel_page_directory->entries[i]));

    page_directory_destroy(user);
}

static void test_map_writes_pte(void)
{
    ASSERT_RETURN(page_map(dir, T_UVA, T_PA, PAGE_WRITABLE) == 0, );

    page_table_t *t = page_table_get(dir, T_UVA);
    ASSERT_RETURN(t, );
    ASSERT(t->entries[PAGE_TABLE_INDEX(T_UVA)] ==
           (T_PA | PAGE_PRESENT | PAGE_WRITABLE));
}

static void test_map_rejects_occupied(void)
{
    ASSERT(page_map(dir, T_UVA, T_PA, 0) == 0);
    ASSERT(page_map(dir, T_UVA, T_PA, 0) == -1);
}

static void test_map_rejects_bad_args(void)
{
    ASSERT(page_map(NULL, T_UVA, T_PA, 0) == -1);
    ASSERT(page_map(dir, T_UVA + 1, T_PA, 0) == -1);
    ASSERT(page_map(dir, T_UVA, T_PA + 1, 0) == -1);
}

static void test_map_rejects_4mb_page(void)
{
    ASSERT(page_map(kernel_page_directory, T_KVA, T_PA, 0) == -1);
    ASSERT(paging_ensure_table(kernel_page_directory, T_KVA) == -1);
    ASSERT(page_table_get(kernel_page_directory, T_KVA) == NULL);
}

static void test_get_adds_offset(void)
{
    uint32_t pa = 0;
    ASSERT(page_map(dir, T_UVA, T_PA, 0) == 0);
    ASSERT(page_get(dir, T_UVA + 0xABC, &pa) == 0);
    ASSERT(pa == T_PA + 0xABC);
}

static void test_get_fails(void)
{
    uint32_t pa;
    ASSERT(page_get(dir, T_UVA, &pa) == -1);
    ASSERT(page_get(NULL, T_UVA, &pa) == -1);
    ASSERT(page_get(dir, T_UVA, NULL) == -1);
}

static void test_unmap(void)
{
    uint32_t pa;
    ASSERT(page_map(dir, T_UVA, T_PA, 0) == 0);
    ASSERT(page_unmap(dir, T_UVA) == 0);
    ASSERT(page_get(dir, T_UVA, &pa) == -1);
    ASSERT(page_unmap(dir, T_UVA) == -1);
}

static void test_unmap_rejects_bad_args(void)
{
    ASSERT(page_unmap(NULL, T_UVA) == -1);
    ASSERT(page_unmap(dir, T_UVA + 1) == -1);
}

static void test_ensure_table(void)
{
    ASSERT(page_table_get(dir, T_UVA) == NULL);
    ASSERT(paging_ensure_table(dir, T_UVA) == 0);

    uint32_t pde = dir->entries[PAGE_DIRECTORY_INDEX(T_UVA)];
    ASSERT(pde & PAGE_PRESENT);
    ASSERT(pde & PAGE_USER);

    ASSERT(paging_ensure_table(dir, T_UVA) == 0);
    ASSERT(dir->entries[PAGE_DIRECTORY_INDEX(T_UVA)] == pde);
}

#define RUN_DIR_TEST(test)                \
    do {                                  \
        size_t pages = mock_used_pages(); \
        dir = page_directory_create();    \
        ASSERT(dir != NULL);              \
        if (dir) {                        \
            RUN_TEST(test);               \
            free_dir(dir);                \
        }                                 \
        ASSERT(mock_used_pages() == pages); /* нет утечек */ \
    } while (0)

int main(void)
{
    int failures_before = g_assert_failures;

    kernel_page_directory = page_directory_create();
    ASSERT_RETURN(kernel_page_directory, 1);
    kernel_page_directory->entries[KERNEL_PDE_START] =
        PAGE_PRESENT | PAGE_WRITABLE | PAGE_SIZE_4MB;

    printf("\n=== PAGING TESTS ===\n");
    RUN_DIR_TEST(test_directory_is_empty);
    RUN_DIR_TEST(test_user_directory_copies_kernel_half);
    RUN_DIR_TEST(test_map_writes_pte);
    RUN_DIR_TEST(test_map_rejects_occupied);
    RUN_DIR_TEST(test_map_rejects_bad_args);
    RUN_DIR_TEST(test_map_rejects_4mb_page);
    RUN_DIR_TEST(test_get_adds_offset);
    RUN_DIR_TEST(test_get_fails);
    RUN_DIR_TEST(test_unmap);
    RUN_DIR_TEST(test_unmap_rejects_bad_args);
    RUN_DIR_TEST(test_ensure_table);

    if (g_assert_failures != failures_before) {
        printf("\n=== PAGING TESTS FAILED ===\n");
        return 1;
    }
    printf("\n=== PAGING TESTS PASSED ===\n");
    return 0;
}