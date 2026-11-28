section .multiboot
align 4

MULTIBOOT_MAGIC equ 0x1BADB002

dd MULTIBOOT_MAGIC
dd 0
dd -(MULTIBOOT_MAGIC)

section .text
global loader
extern kernel_main

loader:
    cli

    mov esi, eax
    mov edi, ebx

    mov esp, stack_top
    xor ebp, ebp

    push edi
    push esi

    call kernel_main

.hang:
    cli
    hlt
    jmp .hang

section .bss
align 16

stack_bottom:
    resb 8192
stack_top:

section .note.GNU-stack noalloc noexec nowrite progbits
