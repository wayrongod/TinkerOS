.global syscall_entry
syscall_entry:
    movq %rsp, syscall_user_rsp(%rip)
    movq %rcx, syscall_user_rip(%rip)
    movq %r11, syscall_user_rflags(%rip)
    movq %rbx, syscall_user_rbx(%rip)
    movq %rbp, syscall_user_rbp(%rip)
    movq %r12, syscall_user_r12(%rip)
    movq %r13, syscall_user_r13(%rip)
    movq %r14, syscall_user_r14(%rip)
    movq %r15, syscall_user_r15(%rip)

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

    cmpq $0, syscall_switch_frame(%rip)
    jne .Lframe_switch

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

.Lframe_switch:
    movq syscall_switch_frame(%rip), %rsp
    movq $0, syscall_switch_frame(%rip)
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rbp
    popq %rdi
    popq %rsi
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    addq $16, %rsp
    iretq

.Lexit:
    int $0xff
    cli
    hlt

    .section .note.GNU-stack,"",@progbits
