#ifndef TINKEROS_SYSCALL_H
#define TINKEROS_SYSCALL_H

#include <stdint.h>

#include <tinkeros/syscall.h>

extern uint64_t syscall_kernel_rsp;
extern uint64_t syscall_exit_requested;
extern uint64_t syscall_switch_frame;
extern uint64_t syscall_deferred_stack_free;
extern uint64_t syscall_user_rsp;
extern uint64_t syscall_user_rip;
extern uint64_t syscall_user_rflags;
extern uint64_t syscall_user_rbx;
extern uint64_t syscall_user_rbp;
extern uint64_t syscall_user_r12;
extern uint64_t syscall_user_r13;
extern uint64_t syscall_user_r14;
extern uint64_t syscall_user_r15;

void syscall_init(void);
uint64_t syscall_dispatch(uint64_t number, uint64_t arg1, uint64_t arg2,
                          uint64_t arg3, uint64_t arg4, uint64_t arg5);

#endif
