#ifndef TINKEROS_KEYBOARD_H
#define TINKEROS_KEYBOARD_H

void keyboard_init(void);
void keyboard_on_irq(void);

/* Returns a translated character, or -1 when the buffer is empty. */
int keyboard_getchar(void);

#endif
