#ifndef TINKEROS_ELF_H
#define TINKEROS_ELF_H

int elf_spawn(const char *path, const char *const *argv, int wait);
void elf_run(const char *path);
void elf_run_bg(const char *path);

#endif
