#include <boot/multiboot.h>


void multiboot_parse_mmap(
    const struct multiboot_info *mbi,
    multiboot_mmap_callback callback
) {
    if (mbi == NULL || callback == NULL)
        return;

    if (!(mbi->flags & MULTIBOOT_INFO_MEM_MAP))
        return;

    uint32_t offset = 0;

    while (offset < mbi->mmap_length) {
        const struct multiboot_mmap_entry *entry =
            (const struct multiboot_mmap_entry *)
            (uintptr_t)(mbi->mmap_addr + offset);

        uint32_t entry_size = entry->size;

        if (entry_size < 20)
            return;

        if (entry_size > mbi->mmap_length - offset - 4)
            return;

        callback(
            entry->addr,
            entry->len,
            entry->type
        );

        offset += entry_size + 4;
    }
}