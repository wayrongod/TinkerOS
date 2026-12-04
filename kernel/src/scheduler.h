#ifndef TINKEROS_SCHEDULER_H
#define TINKEROS_SCHEDULER_H

#include <stdint.h>

#include "interrupts.h"
#include "process.h"

void scheduler_init(uint64_t boot_stack_top);
struct process *scheduler_current(void);
struct interrupt_frame *scheduler_schedule(struct interrupt_frame *frame);
void scheduler_request_exit(uint64_t code);
void scheduler_yield(void);
void scheduler_wait_for(int pid);
void scheduler_wake_pipe(int pipe_id);
void scheduler_wake_signal(int pid);
void scheduler_dump(void);

#endif
