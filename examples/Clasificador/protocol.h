#ifndef LINE_PROTOCOL_H
#define LINE_PROTOCOL_H

#include <stdbool.h>
#include <stdint.h>

#define LINE_PAYLOAD_MAX 64
#define LINE_WIRE_MAX 72
#define LINE_WIDTH 320
#define LINE_HEIGHT 180

enum {
    LINE_HELLO = 0x01, LINE_HELLO_ACK = 0x02,
    LINE_DRAW = 0x10, LINE_FRAME_ACK = 0x11, LINE_RESYNC = 0x12,
    LINE_INPUT = 0x20, LINE_CONSOLE_IN = 0x30
};
enum { LINE_START = 1, LINE_END = 2, LINE_FULL = 4 };
enum { LINE_CLEAR = 1, LINE_RECT = 2, LINE_TEXT = 5 };

typedef struct {
    uint8_t type;
    uint8_t length;
    uint8_t payload[LINE_PAYLOAD_MAX];
} LinePacket;

typedef struct {
    uint8_t bytes[LINE_WIRE_MAX - 1];
    uint8_t length;
    bool overflow;
} LineDecoder;

#ifdef __cplusplus
extern "C" {
#endif
uint8_t line_encode(uint8_t *wire, const LinePacket *packet, uint8_t sequence);
bool line_decode_byte(LineDecoder *decoder, uint8_t byte, LinePacket *packet);
#ifdef __cplusplus
}
#endif

static inline uint16_t line_get16(const uint8_t *p)
{
    return (uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8);
}

static inline void line_put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}
#endif
