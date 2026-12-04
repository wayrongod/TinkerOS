.global _start
.extern main

_start:
    xorq %rbp, %rbp
    movq (%rsp), %rdi
    leaq 8(%rsp), %rsi
    andq $-16, %rsp
    call main

    movl %eax, %edi
    movq $2, %rax
    syscall

.Lhang:
    hlt
    jmp .Lhang

    .section .note.GNU-stack,"",@progbits
