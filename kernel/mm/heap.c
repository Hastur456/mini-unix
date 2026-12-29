#include <mm/heap.h>
#include <lib/string.h>

typedef struct block {
    uint32_t magic;          /* 0xB10CB10C живой, помогает ловить double free */
    uint32_t free;
    size_t   size;           /* размер payload, кратен 8 */
    struct block *next;      /* следующий блок по адресу */
} block_t;

static block_t *head;

void heap_init(void *start, size_t size) {
    if (!start || size <= sizeof(block_t)) {
        head = NULL;
        return;
    }

    head = start;
    head->magic = BLOCK_MAGIC;
    head->free  = 1;
    head->size  = size - sizeof(block_t);
    head->next  = NULL;
}

void *kmalloc(size_t size) {
    if (size == 0 || size > (size_t)-1 - 7) return NULL;
    size = (size + 7) & ~(size_t)7;

    for (block_t *b = head; b; b = b->next) {
        if (!b->free || b->size < size) continue;

        if (b->size >= size + sizeof(block_t) + 8) {   /* split */
            block_t *n = (block_t *)((uint8_t *)(b + 1) + size);
            n->magic = BLOCK_MAGIC;
            n->free  = 1;
            n->size  = b->size - size - sizeof(block_t);
            n->next  = b->next;
            b->next  = n;
            b->size  = size;
        }
        b->free = 0;
        return b + 1;
    }
    return NULL;
}

void kfree(void *ptr) {
    if (!ptr) return;
    block_t *b = (block_t *)ptr - 1;
    if (b->magic != BLOCK_MAGIC || b->free) return;    /* или panic */
    b->free = 1;

    for (block_t *c = head; c; ) {                     /* coalesce */
        if (c->free && c->next && c->next->free) {
            c->size += sizeof(block_t) + c->next->size;
            c->next = c->next->next;
        } else {
            c = c->next;
        }
    }
}

void *krealloc(void *ptr, size_t size) {
    if (!ptr)
        return kmalloc(size);

    if (size == 0) {
        kfree(ptr);
        return NULL;
    }

    block_t *b = (block_t *)ptr - 1;
    if (b->magic != BLOCK_MAGIC || b->free)
        return NULL;

    size_t old_size = b->size;

    if (size > (size_t)-1 - 7)
        return NULL;

    size_t need = (size + 7) & ~(size_t)7;

    if (need <= old_size)       /* уменьшение: оставляем блок как есть */
        return ptr;

    void *new_ptr = kmalloc(size);
    if (!new_ptr)
        return NULL;            /* старый блок остаётся валидным */

    memcpy(new_ptr, ptr, old_size);
    kfree(ptr);

    return new_ptr;
}
