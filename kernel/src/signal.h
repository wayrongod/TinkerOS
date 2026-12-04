#ifndef TINKEROS_SIGNAL_H
#define TINKEROS_SIGNAL_H

#include <tinkeros/syscall.h>

struct process;

#define SIGTRAMP_VA 0x0000000000600000ULL

#define SA_IGNORE 0
#define SA_TERMINATE 1
#define SA_HANDLER 2

void signal_init(struct process *process);
int signal_raise(struct process *process, int sig);
int signal_pick(struct process *process);
int signal_action(struct process *process, int sig);
void signal_inject(struct process *process, int sig);
long signal_set_handler(struct process *process, int sig, uint64_t handler);
int signal_restore(struct process *process, uint64_t sigframe_addr);

#endif
