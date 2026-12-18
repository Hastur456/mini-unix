#include <mm/vm.h>
#include <proc/process.h>

#define VM_USER_START  0x00400000
#define VM_USER_END    0xC0000000

int vm_address_translate(
    vm_space_t *space,
    uint32_t virtual_address,
    uint32_t *physical_address
) {
    if (!space || !physical_address)
        return VM_INVALID;
    
    page_directory_t *directory = space->directory;

    int result = page_get(
        directory,
        virtual_address,
        physical_address
    );

    return result;
}

int vm_address_is_mapped(
    vm_space_t *space,
    uint32_t virtual_address
) {
    if (!space) return VM_ERROR;

    uint32_t phys_address;

    int result = page_get(
        space->directory,
        virtual_address,
        &phys_address
    );

    return result;
}

int vm_region_map(
    vm_space_t *space,
    uint32_t virtual_address,
    uint32_t physical_address,
    size_t size,
    uint32_t flags
) {
    uintptr_t start;
    uintptr_t end;
    uintptr_t address;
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
        if (page_map(
            space->directory,
            virtual_address,
            physical_address,
            flags
        )) return VM_ERROR;

        virtual_address += PAGE_SIZE;
        physical_address += PAGE_SIZE;
    }

    return 0;
}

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

vm_region_t *vm_region_find(
    vm_space_t *space,
    uint32_t virtual_address
) {
    if (!space)
        return NULL;

    vm_region_t *region;

    list_for_each_entry(region, &space->regions, list) {
        uint32_t start = region->base;

        if (region->size > UINT32_MAX - start)
            continue;

        uint32_t end = start + (uint32_t)region->size;

        if (virtual_address >= start &&
            virtual_address < end) {
            return region;
        }
    }

    return NULL;
}

int vm_address_in_region(
    vm_space_t *space,
    uint32_t virtual_address
) {
    if (!space)
        return 0;

    return vm_region_find(space, virtual_address) != NULL;
}

int vm_region_find_free(
    vm_space_t *space,
    size_t size,
    uint32_t *virtual_address
) {
    if (!space || !virtual_address || size == 0)
        return VM_INVALID;

    uint64_t required = (
        ((uint64_t)size + PAGE_SIZE - 1) &
        ~((uint64_t)PAGE_SIZE - 1)
    );

    uint64_t cursor = space->start;
    uint64_t space_end = space->end;

    vm_region_t *region;

    list_for_each_entry(region, &space->regions, list) {
        uint64_t start = region->base;
        uint64_t end = start + region->size;

        if (end > space_end || end < start)
            return VM_ERROR;

        if (start > cursor) {
            uint64_t candidate = (
                (cursor + PAGE_SIZE - 1) &
                ~((uint64_t)PAGE_SIZE - 1)
            );

            if (candidate + required <= start) {
                *virtual_address = (uint32_t)candidate;
                return VM_SUCCESS;
            }
        }

        if (end > cursor)
            cursor = end;
    }

    uint64_t candidate = (
        (cursor + PAGE_SIZE - 1) &
        ~((uint64_t)PAGE_SIZE - 1)
    );

    if (candidate + required <= space_end) {
        *virtual_address = (uint32_t)candidate;
        return VM_SUCCESS;
    }

    return VM_NO_MEMORY;
}

int vm_region_insert(
    vm_space_t *space,
    vm_region_t *region
) {
    if (!space || !region)
        return VM_INVALID;

    if (!region->size)
        return VM_INVALID;

    uint64_t start = region->base;
    uint64_t end = start + region->size;

    if (end > UINT32_MAX + 1ULL)
        return VM_INVALID;

    if (start < space->start || end > space->end)
        return VM_INVALID;

    uint64_t total_size = (uint64_t)space->total_size + region->size;

    if (total_size > SIZE_MAX)
        return VM_INVALID;

    vm_region_t *cur;

    list_for_each_entry(cur, &space->regions, list) {
        uint64_t cs = cur->base;
        uint64_t ce = cs + cur->size;

        if (start < ce && end > cs)
            return VM_ALREADY_MAPPED;

        if (start < cs) {
            list_add_tail(&region->list, &cur->list);
            goto inserted;
        }
    }

    list_add_tail(&region->list, &space->regions);

inserted:
    space->total_size += region->size;
    region->state = VM_REGION_ALLOCATED;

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

    vm_region_t *curr, *next;

    list_for_each_entry_safe(curr, next, &space->regions, list) {
        bool free_phys = !(curr->flags & VM_SHARED);

        vm_region_unmap(space, curr->base, curr->size, free_phys);

        list_del(&curr->list);
        kfree(curr);
    }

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
