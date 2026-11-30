/* Enter the higher-half kernel with a fresh stack and our own page tables. */
    .text
    .globl jump_to_kernel
    .type jump_to_kernel, @function
jump_to_kernel:
    /* System V: rdi = boot_info, rsi = entry, rdx = pml4, rcx = stack_top */
    cld
    movq %rcx, %rsp
    subq $8, %rsp
    movq %rdx, %cr3
    jmpq *%rsi
    ud2
    .size jump_to_kernel, . - jump_to_kernel

    .section .note.GNU-stack,"",@progbits
