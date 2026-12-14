#include <mm/vm.h>
#include <proc/process.h>

#define VM_USER_START  0x00400000
#define VM_USER_END    0xC0000000

int vm_region_unmap(
    vm_space_t *space,
    uint32_t virtual_address,
    size_t size,
    bool free_phys
) {
    uintptr_t start;
    uintptr_t end;
    uintptr_t address;
    uintptr_t physical_address;
    size_t pfn;

    if (!space || !space->directory || size == 0)
        return VM_INVALID;

    if ((virtual_address & (PAGE_SIZE - 1)) != 0)
        return VM_INVALID;

    if ((size & (PAGE_SIZE - 1)) != 0)
        return VM_INVALID;

    start = virtual_address;

    if (size > UINTPTR_MAX - start)
        return VM_INVALID;

    end = start + size;

    if (start < space->start || end > space->end)
        return VM_INVALID;

    for (address = start; address < end; address += PAGE_SIZE) {
        physical_address = 0;

        if (page_get(space->directory,
                     address,
                     &physical_address) != 0)
            continue;

        if (page_unmap(space->directory, address) != 0)
            return VM_ERROR;

        if (free_phys) {
            pfn = VIRT_TO_PFN(PHYS_TO_VIRT(physical_address));

            pmm_free_page(pfn);
        }
    }

    return VM_SUCCESS;
}

vm_space_t *vm_space_create(void) {
    vm_space_t *space = kmalloc(sizeof(vm_space_t));

    if (!space)
        return NULL;

    memset(space, 0, sizeof(vm_space_t));

    space->directory = page_directory_create();

    if (!space->directory) {
        kfree(space);
        return NULL;
    }

    if (!kernel_page_directory) {
        page_directory_destroy(space->directory);
        kfree(space);
        return NULL;
    }

    for (size_t i = KERNEL_PDE_START; i < PAGE_ENTRIES; i++) {
        space->directory->entries[i] =
            kernel_page_directory->entries[i];
    }

    space->start = VM_USER_START;
    space->end = VM_USER_END;

    return space;
}

void vm_space_destroy(vm_space_t *space) {
    if (!space)
        return;

    vm_region_t *curr = space->regions;

    while (curr) {
        vm_region_t *next = curr->next;

        bool free_phys = !(curr->flags & VM_SHARED);

        vm_region_unmap(
            space,
            curr->base,
            curr->size,
            free_phys
        );

        kfree(curr);
        curr = next;
    }

    space->regions = NULL;

    if (space->directory) {
        for (size_t i = 0; i < KERNEL_PDE_START; i++) {
            page_directory_entry_t pde =
                space->directory->entries[i];

            if (!(pde & PAGE_PRESENT))
                continue;

            uintptr_t phys = pde & PAGE_FRAME_MASK;
            page_table_t *table = PHYS_TO_VIRT(phys);

            page_table_destroy(table);

            space->directory->entries[i] = 0;
        }

        page_directory_destroy(space->directory);
    }

    kfree(space);
}

int vm_space_switch(vm_space_t *space) {
    if (!space) return VM_ERROR;

    page_directory_t *directory = space->directory;
    
    if (!directory) return VM_ERROR;

    page_directory_load(directory);

    return VM_SUCCESS;
}

vm_space_t *vm_space_current(void) {
    process_t *proc = process_current();

    if (!proc) return NULL;

    vm_space_t *cur_space = proc->vm_space;

    if (!cur_space) return NULL;

    return cur_space;
}
