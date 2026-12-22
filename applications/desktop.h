#ifndef LINE_DESKTOP_H
#define LINE_DESKTOP_H

#include <stdint.h>

void line_desktop_tick(void *context, uint32_t now_ms);
void line_desktop_send(void);

#endif
