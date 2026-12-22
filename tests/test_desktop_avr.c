#include "protocol.h"

#include <avr_uart.h>
#include <sim_avr.h>
#include <sim_elf.h>
#include <sim_io.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>

static avr_t *avr;
static avr_irq_t *input;
static LineDecoder decoder;
static uint8_t scene[2048];
static size_t scene_length;
static uint16_t frame, low_stack = 0x8ff;
static uint8_t sequence, batch;
static unsigned frames, hellos;
static bool completed;
static unsigned signature_reads;
static uint8_t signature[3];

static void on_output(struct avr_irq_t *irq, uint32_t value, void *context)
{
    (void)irq;
    (void)context;
    LinePacket packet;
    if (!line_decode_byte(&decoder, (uint8_t)value, &packet)) return;

    if (packet.type == LINE_HELLO_ACK) {
        assert(packet.length == 4);
        assert(line_get16(packet.payload) == LINE_WIDTH);
        assert(line_get16(packet.payload + 2) == LINE_HEIGHT);
        ++hellos;
    } else if (packet.type == LINE_DRAW) {
        assert(packet.length >= 4 && !completed);
        const uint8_t flags = packet.payload[3];
        if (flags & LINE_START) {
            assert(flags & LINE_FULL);
            scene_length = 0;
            batch = 0;
            frame = line_get16(packet.payload);
        }
        assert(line_get16(packet.payload) == frame);
        assert(packet.payload[2] == batch++);
        const size_t bytes = packet.length - 4;
        assert(scene_length + bytes <= sizeof scene);
        memcpy(scene + scene_length, packet.payload + 4, bytes);
        scene_length += bytes;
        if (flags & LINE_END) {
            completed = true;
            ++frames;
        }
    } else {
        assert(false);
    }
}

/* simavr 1.6 implements LPM from flash but omits SIGRD. Model only the
 * documented signature-row fetch for one instruction in the test harness. */
static int run_instruction(void)
{
    enum { SPMCSR = 0x57, READ_SIGNATURE = 0x21, Z_LOW = 30, Z_HIGH = 31 };
    if ((avr->data[SPMCSR] & READ_SIGNATURE) != READ_SIGNATURE) return avr_run(avr);

    const uint16_t opcode = line_get16(avr->flash + avr->pc);
    assert((opcode & 0xfe0f) == 0x9004);
    const uint16_t address = line_get16(avr->data + Z_LOW);
    assert(address <= 4 && (address & 1u) == 0 && avr->data[Z_HIGH] == 0);
    const uint8_t saved = avr->flash[address];
    avr->flash[address] = signature[address / 2];
    const int result = avr_run(avr);
    avr->flash[address] = saved;
    avr->data[SPMCSR] &= (uint8_t)~READ_SIGNATURE;
    ++signature_reads;
    return result;
}

static void run_ms(uint16_t millis)
{
    const avr_cycle_count_t deadline = avr->cycle + (avr_cycle_count_t)millis * 16000;
    while (avr->cycle < deadline) {
        const int state = run_instruction();
        assert(state != cpu_Crashed && state != cpu_Done);
        const uint16_t stack = avr->data[0x5d] | (uint16_t)(avr->data[0x5e] << 8);
        if (stack >= 0x100 && stack < low_stack) low_stack = stack;
    }
}

static void send(LinePacket packet)
{
    uint8_t wire[LINE_WIRE_MAX];
    const uint8_t length = line_encode(wire, &packet, sequence++);
    assert(length != 0);
    for (uint8_t i = 0; i < length; ++i) avr_raise_irq(input, wire[i]);
    run_ms(3);
}

static void click(uint16_t x, uint16_t y)
{
    LinePacket packet = {.type = LINE_INPUT, .length = 7};
    packet.payload[2] = 1;
    line_put16(packet.payload + 3, x);
    line_put16(packet.payload + 5, y);
    send(packet);
    packet.payload[2] = 0;
    send(packet);
}

static void key(char byte)
{
    send((LinePacket){.type = LINE_CONSOLE_IN, .length = 1, .payload = {(uint8_t)byte}});
}

static bool has_text(const char *text, uint16_t x, uint16_t y)
{
    for (size_t i = 0; i < scene_length;) {
        assert(i + 2 <= scene_length);
        const uint8_t length = scene[i + 1];
        assert(i + 2 + length <= scene_length);
        const uint8_t *data = scene + i + 2;
        if (scene[i] == LINE_TEXT && length >= 6 && (size_t)(length - 6) == strlen(text) &&
            line_get16(data) == x && line_get16(data + 2) == y &&
            !memcmp(data + 6, text, length - 6)) return true;
        i += 2 + length;
    }
    return false;
}

static bool has_rectangle(uint16_t x, uint16_t y)
{
    for (size_t i = 0; i < scene_length;) {
        assert(i + 2 <= scene_length);
        const uint8_t length = scene[i + 1];
        assert(i + 2 + length <= scene_length);
        const uint8_t *data = scene + i + 2;
        if (scene[i] == LINE_RECT && length == 10 &&
            line_get16(data) == x && line_get16(data + 2) == y) return true;
        i += 2 + length;
    }
    return false;
}

static void wait_for_scene(void)
{
    for (uint8_t i = 0; i < 120 && !completed; ++i) run_ms(2);
    if (!completed) fprintf(stderr, "Timeout after %u frames, %u hellos, %zu scene bytes\n", frames, hellos, scene_length);
    assert(completed);
}

static void acknowledge(void)
{
    LinePacket packet = {.type = LINE_FRAME_ACK, .length = 2};
    line_put16(packet.payload, frame);
    completed = false;
    send(packet);
}

int main(int argc, char **argv)
{
    assert(argc == 2 || (argc == 3 && strcmp(argv[2], "unknown-mcu") == 0));
    const bool unknown_mcu = argc == 3;
    elf_firmware_t firmware = {0};
    assert(elf_read_firmware(argv[1], &firmware) == 0);
    avr = avr_make_mcu_by_name("atmega328p");
    assert(avr && avr_init(avr) == 0);
    avr->run_cycle_count = avr->run_cycle_limit = 1;
    memcpy(signature, avr->signature, sizeof signature);
    if (unknown_mcu) signature[2] = 0xEE;
    firmware.frequency = 16000000;
    avr_load_firmware(avr, &firmware);
    input = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_INPUT);
    avr_irq_t *output = avr_io_getirq(avr, AVR_IOCTL_UART_GETIRQ('0'), UART_IRQ_OUTPUT);
    assert(input && output);
    uint32_t flags = 0;
    avr_ioctl(avr, AVR_IOCTL_UART_SET_FLAGS('0'), &flags);
    avr_irq_register_notify(output, on_output, NULL);

    run_ms(10);
    send((LinePacket){.type = LINE_HELLO});
    wait_for_scene();
    assert(hellos == 1 && has_text("GALAN INDUSTRIES", 81, 73));
    acknowledge();
    run_ms(820);
    assert(!completed);
    wait_for_scene();
    assert(has_text("Line OS Micro", 19, 47));
    acknowledge();

    click(55, 101);
    wait_for_scene();
    assert(signature_reads == 3);
    assert(has_text(unknown_mcu ? "1E 95 EE" : "1E 95 0F", 115, 57));
    assert(has_text(unknown_mcu ? "Firma no reconocida" : "ATmega328P / AVR", 115, 70));
    assert(has_text("16 MHz nominal", 115, 83));
    assert(has_text("/ 2048 B del modelo", 151, 96) != unknown_mcu);
    assert(has_text("1024 B del modelo", 115, 122) != unknown_mcu);
    char flash[11], ram[11];
    snprintf(flash, sizeof flash, "%lu", (unsigned long)(firmware.flashsize));
    snprintf(ram, sizeof ram, "%lu", (unsigned long)(firmware.bsssize + firmware.datasize));
    assert(has_text(flash, 115, 109) && has_text(ram, 115, 96));
    acknowledge();

    click(252, 16);
    wait_for_scene();
    assert(has_text("0", 25, 48));
    acknowledge();

    click(25, 140); /* 0 */
    click(70, 140); /* . */
    click(25, 119); /* 1 */
    key('+');
    key('0');
    key('.');
    key('2');
    key('=');
    wait_for_scene();
    acknowledge();
    wait_for_scene();
    assert(has_text("0.3", 25, 48));
    acknowledge();

    for (const char *keys = "C~7/2="; *keys; ++keys) key(*keys);
    wait_for_scene();
    acknowledge();
    wait_for_scene();
    assert(has_text("-3.5", 25, 48));
    acknowledge();

    for (const char *keys = "C9/0="; *keys; ++keys) key(*keys);
    wait_for_scene();
    acknowledge();
    wait_for_scene();
    assert(has_text("Division por 0", 207, 116));
    acknowledge();

    for (const char *keys = "C999999*999999="; *keys; ++keys) key(*keys);
    wait_for_scene();
    acknowledge();
    wait_for_scene();
    assert(has_text("Fuera de rango", 207, 116));
    acknowledge();

    key(27);
    wait_for_scene();
    assert(has_text("Line OS Micro", 19, 47));
    completed = false; /* Drop ACK, then reconnect without resetting the MCU. */
    run_ms(540);
    send((LinePacket){.type = LINE_RESYNC});
    wait_for_scene();
    assert(hellos == 2 && has_text("Line OS Micro", 19, 47));
    acknowledge();

    click(103, 13);
    wait_for_scene();
    assert(has_text("MENU LINE OS", 19, 44));
    acknowledge();

    click(45, 140);
    wait_for_scene();
    assert(has_text("ADMINISTRADOR DE TAREAS", 19, 44));
    assert(has_text("Activa", 127, 86));
    acknowledge();

    click(62, 142);
    wait_for_scene();
    assert(has_text("Pausada", 127, 86));
    assert(has_text("Activa", 127, 105));
    acknowledge();
    const uint8_t led = avr->data[0x25] & 0x20; /* PORTB/PB5, Uno D13. */
    run_ms(600);
    assert((avr->data[0x25] & 0x20) == led);

    click(63, 142);
    wait_for_scene();
    assert(has_text("Activa", 127, 86));
    acknowledge();
    assert((avr->data[0x25] & 0x20) != led);
    run_ms(500);
    assert((avr->data[0x25] & 0x20) == led);
    click(103, 13);
    wait_for_scene();
    assert(has_text("MENU LINE OS", 19, 44));
    acknowledge();
    click(220, 81);
    wait_for_scene();
    assert(has_text("SPORT AI", 207, 37));
    assert(has_text("LISTO PARA SACAR", 105, 94));
    assert(has_rectangle(21, 92));
    acknowledge();

    key('w');
    bool moved = false;
    for (uint8_t i = 0; i < 5 && !moved; ++i) {
        wait_for_scene();
        moved = has_rectangle(21, 78);
        acknowledge();
    }
    assert(moved);

    key(' ');
    bool saw_play = false;
    for (uint8_t i = 0; i < 8 && !saw_play; ++i) {
        wait_for_scene();
        saw_play = has_text("Y", 266, 37) && (has_text("^", 191, 37) || has_text("v", 191, 37));
        acknowledge();
    }
    assert(saw_play);

    key(' ');
    bool paused = false;
    for (uint8_t i = 0; i < 4 && !paused; ++i) {
        wait_for_scene();
        paused = has_text("PAUSA", 105, 94);
        acknowledge();
    }
    assert(paused);
    run_ms(120);
    assert(!completed);
    printf("%u frames, %u signature-row reads, stack peak observed: %u bytes\n",
           frames, signature_reads, 0x8ffu - low_stack);
    avr_terminate(avr);
}
