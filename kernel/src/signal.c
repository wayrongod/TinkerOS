#include "signal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "interrupts.h"
#include "process.h"
#include "scheduler.h"

#define SIGFRAME_ALIGN 16

struct sigframe {
    struct interrupt_frame frame;
    uint64_t sig;
};

void signal_init(struct process *process) {
    if (process == NULL) {
        return;
    }
    for (int i = 0; i < NSIG; i++) {
        process->signal_handlers[i] = SIG_DFL;
    }
    process->pending_signals = 0;
    process->blocked_signals = 0;
    memset(&process->saved_signal_frame, 0,
           sizeof(process->saved_signal_frame));
}

static bool sig_valid(int sig) {
    return sig > 0 && sig < NSIG;
}

static bool sig_uncatchable(int sig) {
    return sig == SIGKILL || sig == SIGSTOP;
}

int signal_raise(struct process *process, int sig) {
    if (process == NULL || !sig_valid(sig)) {
        return -1;
    }
    if (process->state == PROCESS_FREE || process->state == PROCESS_EXITED) {
        return -1;
    }
    process->pending_signals |= (1u << sig);
    return 0;
}

int signal_pick(struct process *process) {
    if (process == NULL || process->frame == NULL) {
        return 0;
    }
    if ((process->frame->cs & 3) != 3) {
        return 0;
    }
    uint32_t pending = process->pending_signals;
    uint32_t blocked = process->blocked_signals;
    for (int sig = 1; sig < NSIG; sig++) {
        uint32_t bit = 1u << sig;
        if ((pending & bit) == 0) {
            continue;
        }
        if (!sig_uncatchable(sig) && (blocked & bit) != 0) {
            continue;
        }
        process->pending_signals &= ~bit;
        return sig;
    }
    return 0;
}

int signal_action(struct process *process, int sig) {
    if (process == NULL || !sig_valid(sig)) {
        return SA_IGNORE;
    }
    if (sig_uncatchable(sig)) {
        return SA_TERMINATE;
    }
    uint64_t handler = process->signal_handlers[sig];
    if (handler == SIG_IGN) {
        return SA_IGNORE;
    }
    if (handler == SIG_DFL) {
        switch (sig) {
            case SIGCHLD:
            case SIGCONT:
            case SIGSTOP:
                return SA_IGNORE;
            case SIGKILL:
            case SIGTERM:
            case SIGINT:
            case SIGQUIT:
            case SIGHUP:
                return SA_TERMINATE;
            default:
                return SA_IGNORE;
        }
    }
    return SA_HANDLER;
}

long signal_set_handler(struct process *process, int sig, uint64_t handler) {
    if (process == NULL || !sig_valid(sig)) {
        return -1;
    }
    if (sig_uncatchable(sig)) {
        return -1;
    }
    uint64_t previous = process->signal_handlers[sig];
    process->signal_handlers[sig] = handler;
    return (long)previous;
}

void signal_inject(struct process *process, int sig) {
    if (process == NULL || process->frame == NULL) {
        return;
    }
    struct interrupt_frame *frame = process->frame;
    if ((frame->cs & 3) != 3) {
        return;
    }
    uint64_t handler = process->signal_handlers[sig];
    if (handler == SIG_DFL || handler == SIG_IGN) {
        return;
    }

    uint64_t user_rsp = frame->rsp;
    uint64_t sigframe_addr = (user_rsp - sizeof(struct sigframe)
                            - SIGFRAME_ALIGN) & ~(uint64_t)(SIGFRAME_ALIGN - 1);
    uint64_t handler_rsp = sigframe_addr - 8;

    struct sigframe saved;
    memcpy(&saved.frame, frame, sizeof(saved.frame));
    saved.sig = (uint64_t)sig;

    uint64_t *user_stack = (uint64_t *)(uintptr_t)sigframe_addr;
    memcpy(user_stack, &saved, sizeof(saved));
    ((uint64_t *)(uintptr_t)handler_rsp)[0] = SIGTRAMP_VA;

    frame->rsp = handler_rsp;
    frame->rip = handler;
    frame->rdi = (uint64_t)sig;
    frame->rax = 0;
}

int signal_restore(struct process *process, uint64_t sigframe_addr) {
    if (process == NULL || sigframe_addr == 0) {
        return -1;
    }
    struct sigframe saved;
    memcpy(&saved, (const void *)(uintptr_t)sigframe_addr, sizeof(saved));
    memcpy(&process->saved_signal_frame, &saved.frame, sizeof(saved.frame));
    process->pending_signals &= ~(1u << saved.sig);
    return 0;
}
