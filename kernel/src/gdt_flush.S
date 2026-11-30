/* Load our own GDT and reload all segment registers. */
    .text
    .globl gdt_load
    .type gdt_load, @function
gdt_load:
    /* System V: rdi = pointer to struct gdt_pointer */
    lgdt (%rdi)

    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    /* Reload CS with a far return to the next instruction. */
    pushq $0x08
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    /* Load the task register so ring 3 can use TSS.rsp0 later. */
    movw $0x18, %ax
    ltr %ax
    ret
    .size gdt_load, . - gdt_load

    .section .note.GNU-stack,"",@progbits
