#ifndef TINKEROS_SYSCALL_H
#define TINKEROS_SYSCALL_H

#include <stdint.h>

#define SYS_WRITE 1
#define SYS_EXIT  2

extern uint64_t syscall_kernel_rsp;
extern uint64_t syscall_user_rsp;
extern uint64_t syscall_saved_rip;
extern uint64_t syscall_saved_num;

void syscall_init(void);
uint64_t syscall_dispatch(uint64_t number, uint64_t arg1, uint64_t arg2,
                          uint64_t arg3, uint64_t arg4, uint64_t arg5);

#endif
