#ifndef TINKEROS_KEYBOARD_H
#define TINKEROS_KEYBOARD_H

void keyboard_init(void);
void keyboard_on_irq(void);


int keyboard_getchar(void);
int keyboard_pending(void);

#endif
