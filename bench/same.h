#pragma once
#include <stdbool.h>
#include <stdint.h>
void same_setup(void);
bool same_on(void);
void same_start(void);
int same_stop(uint32_t *list);                   // of 4001 numbers
void same_compare(const char *what, const uint32_t *a, int na, const uint32_t *b, int nb);
