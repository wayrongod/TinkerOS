#ifndef TINKEROS_PIPE_H
#define TINKEROS_PIPE_H

#include <stddef.h>

#define PIPE_MAX 16
#define PIPE_BUFFER_SIZE 4096

void pipe_init(void);
int pipe_alloc(void);
void pipe_add_ref(int pipe_id, int write_end);
void pipe_drop_ref(int pipe_id, int write_end);
int pipe_write_refs(int pipe_id);
int pipe_read_refs(int pipe_id);
size_t pipe_available(int pipe_id);
size_t pipe_space(int pipe_id);
int pipe_read_data(int pipe_id, void *buffer, size_t count);
int pipe_write_data(int pipe_id, const void *buffer, size_t count);

#endif
