#ifndef MOTOR_SERIAL_H
#define MOTOR_SERIAL_H
#include <stdbool.h>
#include <stdint.h>

void serial_init(void);
void serial_write(const char *line);
bool serial_read(uint8_t *byte, bool *lost);
#endif
