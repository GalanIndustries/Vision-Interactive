#ifndef LINE_DRAW_H
#define LINE_DRAW_H

#include "protocol.h"

typedef struct {
    LinePacket *packet;
    uint8_t skip;
    uint8_t emitted;
    bool more;
} DrawList;

/* Replay the snapshot, skipping operations already sent. Only one packet
 * is buffered, so the AVR never stores a framebuffer or a whole scene. */
void line_draw_clear(DrawList *list, uint16_t color);
void line_draw_rect(DrawList *list, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
/* flash selects an AVR PROGMEM string. Text must fit in one packet. */
void line_draw_text(DrawList *list, uint16_t x, uint16_t y, uint16_t color, const char *str, bool flash);

#endif
