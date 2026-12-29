
#include <mm/heap.h>
 
/* Подключается флагом -Wl,--wrap=heap_init */
void __real_heap_init(void *start, size_t size);
 
void __wrap_heap_init(void *start, size_t size)
{
    static uint8_t ram[HEAP_SIZE] __attribute__((aligned(8)));
 
    (void)start;    /* адрес ядра, на хосте его нет */
    __real_heap_init(ram, size < sizeof(ram) ? size : sizeof(ram));
}
 