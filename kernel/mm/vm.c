#include <mm/vm.h>

#define VM_USER_START  0x00400000
#define VM_USER_END    0xC0000000

vm_space_t *vm_space_create(void) {
    vm_space_t *space;

    space = kmalloc(sizeof(vm_space_t));

    if (!space)
        return NULL;
    
    memset(space, 0, sizeof(vm_space_t));

    space->directory = page_directory_create();

    if (!space->directory) {
        kfree(space);
        return NULL;
    }

    for (size_t i = KERNEL_PDE_START; i < PAGE_ENTRIES; i++) {
        space->directory->entries[i] = kernel_page_directory->entries[i];
    }

    space->start = VM_USER_START;
    space->end = VM_USER_END;

    space->total_size = 0;

    space->regions = NULL;

    return space;
}
void vm_space_destroy(vm_space_t *space);
int vm_space_switch(vm_space_t *space);
vm_space_t *vm_space_current(void);