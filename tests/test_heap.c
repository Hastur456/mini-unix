#include <mm/heap.h>
#include <lib/string.h>
#include "tests.h"

#define T_HEAP_SIZE 4096

static uint8_t arena[T_HEAP_SIZE] __attribute__((aligned(8)));

/* Копия block_t из heap.c: менять вместе с оригиналом */
struct test_block {
    uint32_t magic;
    uint32_t free;
    size_t size;
    struct test_block *next;
};

static void test_reset(void)
{
    memset(arena, 0, sizeof(arena));
    heap_init(arena, sizeof(arena));
}

/* Блоки покрывают арену без дыр, соседние свободные всегда слиты */
static void test_assert_consistent(void)
{
    struct test_block *b = (struct test_block *)arena;

    while (b) {
        uint8_t *end = (uint8_t *)(b + 1) + b->size;

        ASSERT_RETURN(b->magic == BLOCK_MAGIC, );
        ASSERT(b->free == 0 || b->free == 1);
        ASSERT((b->size & 7) == 0);
        ASSERT_RETURN(end <= arena + sizeof(arena), );

        if (b->next) {
            ASSERT_RETURN((uint8_t *)b->next == end, );
            ASSERT(!(b->free && b->next->free));
        } else {
            ASSERT(end == arena + sizeof(arena));
        }

        b = b->next;
    }
}

static int in_arena(const void *p, size_t n)
{
    const uint8_t *b = p;
    return b >= arena && b + n <= arena + sizeof(arena);
}

/* Размер самого большого возможного блока в пустой арене (= заголовок вычтен) */
static size_t max_alloc(void)
{
    for (size_t s = T_HEAP_SIZE; s; s -= 8) {
        void *p = kmalloc(s);
        if (p) {
            kfree(p);
            return s;
        }
    }
    return 0;
}

/* Initialization */

static void test_heap_bad_init(void)
{
    heap_init(NULL, T_HEAP_SIZE);
    ASSERT(kmalloc(8) == NULL);

    heap_init(arena, 4);            /* меньше заголовка */
    ASSERT(kmalloc(1) == NULL);
}

/* Allocation */

static void test_heap_basic(void)
{
    test_reset();
    uint8_t *a = kmalloc(1);
    uint8_t *b = kmalloc(13);
    uint8_t *c = kmalloc(64);
    ASSERT_RETURN(a && b && c, );

    ASSERT(((uintptr_t)a & 7) == 0);
    ASSERT(((uintptr_t)b & 7) == 0);
    ASSERT(((uintptr_t)c & 7) == 0);
    ASSERT(in_arena(a, 1) && in_arena(b, 13) && in_arena(c, 64));

    /* блоки не пересекаются */
    memset(a, 0xAA, 1);
    memset(b, 0xBB, 13);
    memset(c, 0xCC, 64);
    ASSERT(a[0] == 0xAA);
    ASSERT(b[0] == 0xBB && b[12] == 0xBB);
    ASSERT(c[0] == 0xCC && c[63] == 0xCC);

    kfree(a);
    kfree(b);
    kfree(c);

    test_assert_consistent();
}

static void test_heap_edge_sizes(void)
{
    test_reset();
    ASSERT(kmalloc(0) == NULL);
    ASSERT(kmalloc((size_t)-1) == NULL);
    ASSERT(kmalloc((size_t)-1 - 7) == NULL);
    ASSERT(kmalloc(T_HEAP_SIZE) == NULL);   /* заголовок не помещается */
    kfree(NULL);                            /* не должен падать */
}

/* Deallocation */

static void test_heap_reuse_and_coalesce(void)
{
    test_reset();
    size_t max = max_alloc();
    ASSERT_RETURN(max > 0, );

    void *a = kmalloc(128);
    void *b = kmalloc(128);
    void *c = kmalloc(128);
    ASSERT_RETURN(a && b && c, );

    kfree(b);
    ASSERT(kmalloc(128) == b);      /* first fit берёт дыру */
    kfree(b);

    /* освобождаем соседей с обеих сторон: всё должно слиться */
    kfree(a);
    kfree(c);
    void *big = kmalloc(max);
    ASSERT(big == a);
    kfree(big);

    test_assert_consistent();
}

static void test_heap_exhaustion(void)
{
    test_reset();
    size_t max = max_alloc();
    void *p[128];
    int n = 0;

    while (n < 128 && (p[n] = kmalloc(64)) != NULL)
        n++;

    ASSERT(n > 0 && n < 128);
    ASSERT(kmalloc(64) == NULL);

    for (int i = 0; i < n; i += 2) kfree(p[i]);
    for (int i = 1; i < n; i += 2) kfree(p[i]);

    ASSERT(max_alloc() == max);     /* фрагментации не осталось */

    test_assert_consistent();
}

static void test_heap_double_and_bad_free(void)
{
    test_reset();
    void *a = kmalloc(32);
    void *guard = kmalloc(32);
    ASSERT_RETURN(a && guard, );

    kfree(a);
    kfree(a);                       /* double free игнорируется */

    void *x = kmalloc(32);
    void *y = kmalloc(32);
    ASSERT(x == a);
    ASSERT(y != NULL && y != x);

    /* указатель в середину блока: magic не совпадает */
    uint8_t *z = kmalloc(64);
    ASSERT_RETURN(z, );
    memset(z, 0, 64);
    kfree(z + 32);
    ASSERT(kmalloc(64) != z);       /* z всё ещё занят */

    test_assert_consistent();
}

/* Reallocation */

static void test_heap_krealloc(void)
{
    test_reset();

    uint8_t *p = krealloc(NULL, 32);
    ASSERT_RETURN(p, );
    for (int i = 0; i < 32; i++) p[i] = (uint8_t)i;

    ASSERT(krealloc(p, 8) == p);    /* уменьшение на месте */
    ASSERT(krealloc(p, 32) == p);

    void *guard = kmalloc(16);
    ASSERT(guard != NULL);

    uint8_t *q = krealloc(p, 256);
    ASSERT_RETURN(q && q != p, );
    for (int i = 0; i < 32; i++) ASSERT(q[i] == (uint8_t)i);

    /* неудача: старый блок жив и не изменён */
    ASSERT(krealloc(q, T_HEAP_SIZE * 2) == NULL);
    ASSERT(krealloc(q, (size_t)-1) == NULL);
    ASSERT(q[31] == 31);

    ASSERT(krealloc(q, 0) == NULL); /* = kfree */
    ASSERT(krealloc(q, 16) == NULL);/* уже освобождён */

    test_assert_consistent();
}

/* Test runner */

int main(void)
{
    int failures_before = g_assert_failures;

    printf("\n=== HEAP TESTS ===\n");

    RUN_TEST(test_heap_bad_init);

    RUN_TEST(test_heap_basic);
    RUN_TEST(test_heap_edge_sizes);

    RUN_TEST(test_heap_reuse_and_coalesce);
    RUN_TEST(test_heap_exhaustion);
    RUN_TEST(test_heap_double_and_bad_free);

    RUN_TEST(test_heap_krealloc);

    if (g_assert_failures == failures_before) {
        printf("\n=== HEAP TESTS PASSED ===\n");
        return 0;
    }

    printf("\n=== HEAP TESTS FAILED ===\n");
    return 1;
}