#include "pipe.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "scheduler.h"

struct pipe {
    bool used;
    uint8_t buffer[PIPE_BUFFER_SIZE];
    size_t head;
    size_t tail;
    size_t count;
    int read_refs;
    int write_refs;
};

static struct pipe pipes[PIPE_MAX];

static struct pipe *pipe_get(int pipe_id) {
    if (pipe_id < 0 || pipe_id >= PIPE_MAX || !pipes[pipe_id].used) {
        return NULL;
    }
    return &pipes[pipe_id];
}

void pipe_init(void) {
    memset(pipes, 0, sizeof(pipes));
}

int pipe_alloc(void) {
    for (int i = 0; i < PIPE_MAX; i++) {
        if (pipes[i].used) {
            continue;
        }
        memset(&pipes[i], 0, sizeof(pipes[i]));
        pipes[i].used = true;
        return i;
    }
    return -1;
}

void pipe_add_ref(int pipe_id, int write_end) {
    struct pipe *pipe = pipe_get(pipe_id);
    if (pipe == NULL) {
        return;
    }
    if (write_end) {
        pipe->write_refs++;
    } else {
        pipe->read_refs++;
    }
}

void pipe_drop_ref(int pipe_id, int write_end) {
    struct pipe *pipe = pipe_get(pipe_id);
    if (pipe == NULL) {
        return;
    }
    if (write_end) {
        if (pipe->write_refs > 0) {
            pipe->write_refs--;
        }
    } else if (pipe->read_refs > 0) {
        pipe->read_refs--;
    }

    scheduler_wake_pipe(pipe_id);

    if (pipe->read_refs == 0 && pipe->write_refs == 0) {
        memset(pipe, 0, sizeof(*pipe));
    }
}

int pipe_write_refs(int pipe_id) {
    struct pipe *pipe = pipe_get(pipe_id);
    return pipe != NULL ? pipe->write_refs : 0;
}

int pipe_read_refs(int pipe_id) {
    struct pipe *pipe = pipe_get(pipe_id);
    return pipe != NULL ? pipe->read_refs : 0;
}

size_t pipe_available(int pipe_id) {
    struct pipe *pipe = pipe_get(pipe_id);
    return pipe != NULL ? pipe->count : 0;
}

size_t pipe_space(int pipe_id) {
    struct pipe *pipe = pipe_get(pipe_id);
    return pipe != NULL ? PIPE_BUFFER_SIZE - pipe->count : 0;
}

int pipe_read_data(int pipe_id, void *buffer, size_t count) {
    struct pipe *pipe = pipe_get(pipe_id);
    if (pipe == NULL || buffer == NULL) {
        return -1;
    }

    uint8_t *destination = (uint8_t *)buffer;
    size_t read = 0;
    while (read < count && pipe->count > 0) {
        destination[read++] = pipe->buffer[pipe->tail];
        pipe->tail = (pipe->tail + 1) % PIPE_BUFFER_SIZE;
        pipe->count--;
    }

    if (read > 0) {
        scheduler_wake_pipe(pipe_id);
    }
    return (int)read;
}

int pipe_write_data(int pipe_id, const void *buffer, size_t count) {
    struct pipe *pipe = pipe_get(pipe_id);
    if (pipe == NULL || buffer == NULL) {
        return -1;
    }

    const uint8_t *source = (const uint8_t *)buffer;
    size_t written = 0;
    while (written < count && pipe->count < PIPE_BUFFER_SIZE) {
        pipe->buffer[pipe->head] = source[written++];
        pipe->head = (pipe->head + 1) % PIPE_BUFFER_SIZE;
        pipe->count++;
    }

    if (written > 0) {
        scheduler_wake_pipe(pipe_id);
    }
    return (int)written;
}
