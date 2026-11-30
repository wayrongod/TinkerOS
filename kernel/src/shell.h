#ifndef TINKEROS_SHELL_H
#define TINKEROS_SHELL_H

#include "tinkeros/boot_info.h"

void shell_init(const struct boot_info *info);
void shell_run(void);

#endif
