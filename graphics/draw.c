#include "draw.h"

#include <avr/pgmspace.h>
#include <string.h>

static uint8_t *op(DrawList *list, uint8_t code, uint8_t length)
{
    if (list->skip) {
        --list->skip;
        return NULL;
    }
    LinePacket *packet = list->packet;
    if (list->more || packet->length + 2u + length > LINE_PAYLOAD_MAX) {
        list->more = true;
        return NULL;
    }
    packet->payload[packet->length++] = code;
    packet->payload[packet->length++] = length;
    uint8_t *data = packet->payload + packet->length;
    packet->length += length;
    ++list->emitted;
    return data;
}

void line_draw_rect(DrawList *list, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    uint8_t *data = op(list, LINE_RECT, 10);
    if (!data) return;
    line_put16(data, x);
    line_put16(data + 2, y);
    line_put16(data + 4, w);
    line_put16(data + 6, h);
    line_put16(data + 8, color);
}

void line_draw_text(DrawList *list, uint16_t x, uint16_t y, uint16_t color, const char *str, bool flash)
{
    size_t size = flash ? strlen_P(str) : strlen(str);
    /* The batch header, operation header and text metadata take 12 bytes. */
    if (size > LINE_PAYLOAD_MAX - 12) size = LINE_PAYLOAD_MAX - 12;
    uint8_t *data = op(list, LINE_TEXT, (uint8_t)(6 + size));
    if (!data) return;
    line_put16(data, x);
    line_put16(data + 2, y);
    line_put16(data + 4, color);
    if (flash) memcpy_P(data + 6, str, size);
    else memcpy(data + 6, str, size);
}

void line_draw_clear(DrawList *list, uint16_t color)
{
    uint8_t *data = op(list, LINE_CLEAR, 2);
    if (data) line_put16(data, color);
}
