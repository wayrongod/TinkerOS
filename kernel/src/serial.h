#ifndef TINKEROS_SERIAL_H
#define TINKEROS_SERIAL_H

void serial_init(void);
void serial_putc(char character);
void serial_write(const char *string);

int serial_trygetc(void);
int serial_pending(void);

#endif
