.global syscall_entry
syscall_entry:
    pushq %r10
    movq %rsp, %r10
    movq syscall_kernel_rsp(%rip), %rsp
    pushq %r10
    pushq %rcx
    pushq %r11
    pushq %rdi
    pushq %rsi
    pushq %rdx
    pushq %r8
    pushq %r9
    movq (%r10), %r10
    pushq %r10
    movq $0, syscall_exit_requested(%rip)
    cld

    movq %r8, %r9
    movq %r10, %r8
    movq %rdx, %rcx
    movq %rsi, %rdx
    movq %rdi, %rsi
    movq %rax, %rdi

    call syscall_dispatch

    cmpq $0, syscall_exit_requested(%rip)
    jne .Lexit

    popq %r10
    popq %r9
    popq %r8
    popq %rdx
    popq %rsi
    popq %rdi
    popq %r11
    popq %rcx
    popq %r10
    leaq 8(%r10), %rsp
    sysretq

.Lexit:
    int $0xff
    cli
    hlt

    .section .note.GNU-stack,"",@progbits
