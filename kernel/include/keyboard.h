#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdint.h>

void keyboard_init(void);
char keyboard_getchar(void);

/* Dipanggil berkala saat keyboard menunggu input (untuk dashboard live). */
void keyboard_set_wait_hook(void (*hook)(void));

#endif