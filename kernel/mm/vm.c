#include <mm/vm.h>
#include <proc/process.h>

#define VM_USER_START  0x00400000
#define VM_USER_END    0xC0000000

#define VM_KERNEL_START 0xF8000000u
#define VM_KERNEL_END   0xF9000000u 

/*
 * VM initialization
 */

vm_space_t kernel_space;

int vm_init(void)
{
    if (!kernel_page_directory)
        return VM_ERROR;

    for (size_t i = KERNEL_PDE_START; i < PAGE_ENTRIES; i++) {
        page_directory_entry_t pde = kernel_page_directory->entries[i];

        if (pde & PAGE_PRESENT)
            continue;

        page_table_t *table = page_table_create();
        if (!table)
            return VM_NO_MEMORY;

        kernel_page_directory->entries[i] =
            (uint32_t)VIRT_TO_PHYS(table) | PAGE_PRESENT | PAGE_WRITABLE;
    }

    paging_flush_tlb();

    return VM_SUCCESS;
}

uint32_t vm_flags_to_pte(uint32_t flags)
{
    uint32_t pte = PAGE_PRESENT;

    if (flags & VM_WRITE)
        pte |= PAGE_WRITABLE;

    if (flags & VM_USER)
        pte |= PAGE_USER;

    return pte;
}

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
    if (!space)
        return 0;

    uint32_t phys_address;

    return page_get(space->directory, virtual_address, &phys_address) == 0;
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

    uint32_t pte = vm_flags_to_pte(flags);

    for (address = start; address < end; address += PAGE_SIZE) {
        if (page_map(space->directory, address, physical_address, pte)) {
            if (address > start)
                vm_region_unmap(space, start, address - start, false);
            return VM_ERROR;
        }

        physical_address += PAGE_SIZE;
    }

    return VM_SUCCESS;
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
    struct list_head *insert_before = &space->regions;

    list_for_each_entry(cur, &space->regions, list) {
        uint64_t cs = cur->base;
        uint64_t ce = cs + cur->size;

        if (start < ce && end > cs)
            return VM_ALREADY_MAPPED;

        if (start < cs) {
            insert_before = &cur->list;
            break;
        }
    }

    list_add_tail(&region->list, insert_before);

    space->total_size += region->size;
    region->state = VM_REGION_ALLOCATED;

    return VM_SUCCESS;
}

int vm_region_remove(
    vm_space_t *space,
    vm_region_t *region
) {
    if (!space || !region)
        return VM_INVALID;

    if (!region->size)
        return VM_INVALID;

    vm_region_t *cur;
    bool found = false; 

    list_for_each_entry(cur, &space->regions, list) {
        if (cur == region) {
            found = true;
            break;
        }
    }

    if (!found) return VM_NOT_MAPPED;

    if (space->total_size < region->size)
        return VM_ERROR;

    list_del_init(&cur->list);

    space->total_size -= region->size;
    region->state = VM_REGION_FREE;

    return VM_SUCCESS;
}

/*
 * Address space management
 */

vm_space_t *vm_space_create(void) {
    vm_space_t *space = kmalloc(sizeof(vm_space_t));

    if (!space)
        return NULL;

    memset(space, 0, sizeof(vm_space_t));

    INIT_LIST_HEAD(&space->regions);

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

/*
 * Virtual memory allocation
 */

static void *vm_alloc_rollback(
    vm_space_t *space,
    vm_region_t *region,
    uint32_t mapped_bytes
) {
    if (mapped_bytes > 0)
        vm_region_unmap(space, region->base, mapped_bytes, true);

    vm_region_remove(space, region);
    kfree(region);

    return NULL;
}

void *vm_alloc_impl(vm_space_t *space, size_t size, uint32_t flags,
                    vm_frame_alloc_t alloc_frame)
{
    if (!space || !space->directory || size == 0 || !alloc_frame)
        return NULL;

    if (size > SIZE_MAX - (PAGE_SIZE - 1))
        return NULL;

    size = (size + PAGE_SIZE - 1) & ~(size_t)(PAGE_SIZE - 1);

    uint32_t va;

    if (vm_region_find_free(space, size, &va) != VM_SUCCESS)
        return NULL;

    vm_region_t *r = kmalloc(sizeof(*r));

    if (!r)
        return NULL;

    r->base  = va;
    r->size  = size;
    r->flags = flags;
    r->state = VM_REGION_FREE;

    if (vm_region_insert(space, r) != VM_SUCCESS) {
        kfree(r);
        return NULL;
    }

    uint32_t pte = vm_flags_to_pte(flags);

    for (uint32_t off = 0; off < size; off += PAGE_SIZE) {
        size_t pfn = alloc_frame();

        if (pfn == PMM_ERROR)
            return vm_alloc_rollback(space, r, off);

        /* Обнуляем через HHDM до маппинга: пользователь не увидит чужие данные */
        memset(PFN_TO_VIRT(pfn), 0, PAGE_SIZE);

        if (page_map(space->directory, va + off,
                     (uint32_t)(pfn << PAGE_SHIFT), pte) != 0) {
            pmm_free_page(pfn);
            return vm_alloc_rollback(space, r, off);
        }
    }

    r->state = VM_REGION_MAPPED;

    return (void *)va;
}

void *vm_alloc(vm_space_t *space, size_t size, uint32_t flags)
{
    return vm_alloc_impl(space, size, flags, pmm_alloc_page);
}

int vm_free(
    vm_space_t *space,
    void *address
) {
    if (!space || !address)
        return VM_ERROR;

    vm_region_t *region = vm_region_find(
        space,
        (uint32_t)(uintptr_t)address
    );

    if (!region)
        return VM_NOT_MAPPED;

    bool free_phys = !(region->flags & VM_SHARED);

    int result = vm_region_unmap(
        space,
        region->base,
        region->size,
        free_phys
    );

    if (result != VM_SUCCESS)
        return result;

    result = vm_region_remove(space, region);

    if (result != VM_SUCCESS)
        return result;

    kfree(region);

    return VM_SUCCESS;
}