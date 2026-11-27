#include <boot/multiboot.h>

int multiboot_parse_mmap(
    const struct multiboot_info *mbi,
    multiboot_mmap_callback callback
) {
    if (mbi == NULL || callback == NULL)
        return -1;

    if (!(mbi->flags & MULTIBOOT_INFO_MEM_MAP))
        return -1;

    uint32_t offset = 0;

    while (offset < mbi->mmap_length) {
        if (mbi->mmap_length - offset < 4)
            return -1;

        const struct multiboot_mmap_entry *entry =
            (const struct multiboot_mmap_entry *)
            (uintptr_t)(mbi->mmap_addr + offset);

        uint32_t entry_size = entry->size;

        if (entry_size < 20)
            return -1;

        if (entry_size > mbi->mmap_length - offset - 4)
            return -1;

        if (callback(
            entry->addr,
            entry->len,
            entry->type
        ) != 0)
            return -1;

        offset += entry_size + 4;
    }

    return 0;
}