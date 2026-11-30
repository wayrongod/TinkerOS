#ifndef TINKEROS_GPT_H
#define TINKEROS_GPT_H

#include <stdbool.h>
#include <stdint.h>

bool gpt_find_esp(uint64_t *start_lba, uint64_t *size_lba);

#endif
