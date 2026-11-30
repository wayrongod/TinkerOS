#ifndef TINKEROS_SERIAL_H
#define TINKEROS_SERIAL_H

void serial_init(void);
void serial_putc(char character);
void serial_write(const char *string);
/* Returns the next received byte, or -1 when the UART has nothing. */
int serial_trygetc(void);

#endif
