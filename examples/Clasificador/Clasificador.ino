#include "modelo.h"
#include "protocol.h"

struct Muestra { int8_t x, y; };
constexpr Muestra muestras[] = {{-4, 1}, {-3, 3}, {3, 1}, {0, -2}};
LineDecoder decoder{};
uint8_t secuencia = 0;
uint16_t fotograma = 0;
bool conectado = false;
bool espera_ack = false;
unsigned long ultimo_envio = 0;

void enviar(const LinePacket &paquete) {
    uint8_t datos[LINE_WIRE_MAX];
    const uint8_t longitud = line_encode(datos, &paquete, secuencia++);
    Serial.write(datos, longitud);
}

void recibir(const LinePacket &paquete) {
    if (paquete.type == LINE_HELLO && paquete.length == 0) {
        LinePacket respuesta{};
        respuesta.type = LINE_HELLO_ACK;
        respuesta.length = 4;
        line_put16(respuesta.payload, LINE_WIDTH);
        line_put16(respuesta.payload + 2, LINE_HEIGHT);
        enviar(respuesta);
        conectado = true;
        espera_ack = false;
    } else if (paquete.type == LINE_FRAME_ACK && paquete.length == 2 &&
               line_get16(paquete.payload) == fotograma) {
        espera_ack = false;
    } else if (paquete.type == LINE_RESYNC && paquete.length == 0) {
        espera_ack = false;
    }
}

void dibujar(Muestra muestra) {
    const long puntuacion = static_cast<long>(PESO_X) * muestra.x +
                            static_cast<long>(PESO_Y) * muestra.y + SESGO;
    char texto[36];
    snprintf(texto, sizeof texto, "x=%d y=%d clase=%d score=%ld",
             muestra.x, muestra.y, puntuacion >= 0, puntuacion);
    const uint8_t longitud = strlen(texto);

    LinePacket cuadro{};
    cuadro.type = LINE_DRAW;
    line_put16(cuadro.payload, ++fotograma);
    cuadro.payload[3] = LINE_START | LINE_END | LINE_FULL;
    cuadro.payload[4] = LINE_CLEAR;
    cuadro.payload[5] = 2;
    line_put16(cuadro.payload + 6, 0x0841);
    cuadro.payload[8] = LINE_TEXT;
    cuadro.payload[9] = 6 + longitud;
    line_put16(cuadro.payload + 10, 20);
    line_put16(cuadro.payload + 12, 64);
    line_put16(cuadro.payload + 14, puntuacion >= 0 ? 0x07EF : 0xFFFF);
    memcpy(cuadro.payload + 16, texto, longitud);
    cuadro.length = 16 + longitud;
    enviar(cuadro);
    espera_ack = true;
}

void setup() {
    Serial.begin(115200);
}

void loop() {
    LinePacket recibido{};
    while (Serial.available()) {
        if (line_decode_byte(&decoder, Serial.read(), &recibido)) recibir(recibido);
    }
    const unsigned long ahora = millis();
    const unsigned long intervalo = espera_ack ? 500 : 200;
    if (conectado && ahora - ultimo_envio >= intervalo) {
        ultimo_envio = ahora;
        const auto indice = (ahora / 2000) % (sizeof muestras / sizeof muestras[0]);
        dibujar(muestras[indice]);
    }
}
