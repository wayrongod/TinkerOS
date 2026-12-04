#ifndef TINKEROS_ELF_H
#define TINKEROS_ELF_H

struct process;

int elf_spawn(const char *path, const char *const *argv, int wait);
int elf_exec(struct process *process, const char *path,
             const char *const *argv);
void elf_run(const char *path);
void elf_run_bg(const char *path);

#endif
