#include "protocol.h"

#include <string.h>

static uint16_t crc16(const uint8_t *bytes, uint8_t length)
{
    uint16_t crc = 0xffff;
    for (uint8_t i = 0; i < length; ++i) {
        crc ^= (uint16_t)((uint16_t)bytes[i] << 8);
        for (uint8_t bit = 0; bit < 8; ++bit) {
            const bool high = (crc & 0x8000u) != 0;
            crc = (uint16_t)(crc << 1);
            if (high) crc ^= 0x1021;
        }
    }
    return crc;
}

uint8_t line_encode(uint8_t *wire, const LinePacket *packet, uint8_t sequence)
{
    if (packet->length > LINE_PAYLOAD_MAX) return 0;
    uint8_t raw[LINE_PAYLOAD_MAX + 6] = {1, packet->type, sequence, packet->length};
    memcpy(raw + 4, packet->payload, packet->length);
    const uint8_t body = (uint8_t)(packet->length + 4);
    line_put16(raw + body, crc16(raw, body));

    uint8_t start = 0;
    uint8_t end = 1;
    for (uint8_t i = 0; i < body + 2; ++i) {
        if (raw[i] == 0) {
            wire[start] = (uint8_t)(end - start);
            start = end++;
        } else {
            wire[end++] = raw[i];
        }
    }
    wire[start] = (uint8_t)(end - start);
    wire[end++] = 0;
    return end;
}

bool line_decode_byte(LineDecoder *decoder, uint8_t byte, LinePacket *packet)
{
    if (byte) {
        if (decoder->length < sizeof decoder->bytes) {
            decoder->bytes[decoder->length++] = byte;
        } else {
            decoder->overflow = true;
        }
        return false;
    }

    const uint8_t length = decoder->length;
    const bool overflow = decoder->overflow;
    decoder->length = 0;
    decoder->overflow = false;
    if (overflow || length < 7) return false;

    uint8_t raw[LINE_PAYLOAD_MAX + 6];
    uint8_t offset = 0;
    for (uint8_t i = 0; i < length;) {
        const uint8_t count = decoder->bytes[i++];
        if (count == 0 || count - 1 > length - i) return false;
        for (uint8_t j = 1; j < count; ++j) raw[offset++] = decoder->bytes[i++];
        if (i != length) raw[offset++] = 0;
    }
    if (raw[0] != 1 || raw[3] > LINE_PAYLOAD_MAX || offset != raw[3] + 6 ||
        line_get16(raw + offset - 2) != crc16(raw, (uint8_t)(offset - 2))) return false;
    packet->type = raw[1];
    packet->length = raw[3];
    memcpy(packet->payload, raw + 4, packet->length);
    return true;
}
