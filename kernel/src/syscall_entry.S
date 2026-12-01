.global syscall_entry
syscall_entry:
    movq %rax, syscall_saved_num(%rip)
    movq %rcx, syscall_saved_rip(%rip)
    movq %rsp, syscall_user_rsp(%rip)
    movq syscall_kernel_rsp(%rip), %rsp

    pushq %r11

    movq %r8, %r9
    movq %r10, %r8
    movq %rdx, %rcx
    movq %rsi, %rdx
    movq %rdi, %rsi
    movq syscall_saved_num(%rip), %rdi

    call syscall_dispatch

    cmpq $1, %rax
    je .Lexit

    popq %r11
    movq syscall_saved_rip(%rip), %rcx
    movq syscall_user_rsp(%rip), %rsp
    sysretq

.Lexit:
    popq %r11
    int $0xff
    cli
    hlt
