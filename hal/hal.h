#ifndef LINE_HAL_H
#define LINE_HAL_H

#include <stdbool.h>
#include <stdint.h>

void line_hal_init(void);
uint32_t line_hal_millis(void);
uint32_t line_hal_mcu_signature(void);
void line_hal_led(bool on);
bool line_hal_adc_a0(uint16_t *sample);
bool line_hal_uart_try_read(uint8_t *byte);
bool line_hal_uart_try_write(uint8_t byte);

#endif
