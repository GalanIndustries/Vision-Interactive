#include "desktop.h"
#include "calc.h"
#include "hal.h"
#include "draw.h"
#include "scheduler.h"
#include "pong.h"

#include <avr/pgmspace.h>
#include <stdbool.h>
#include <stdlib.h>

#define BG 0x0844
#define PANEL 0x1128
#define BUTTON 0x19cd
#define ACCENT 0x5f16
#define TEXT 0xf7be
#define MUTED 0x9d56

enum { HOME, SYSTEM, CALCULATOR, BOOT, MENU, TASKS, PONG };
enum { LED_TASK_ID = 1, DESKTOP_TASK_ID = 2 };

extern uint8_t __data_start, __data_end, __bss_end, _etext;

static LineCalc calc;
static LinePong pong;
static LinePongFrame render_pong;
static uint32_t pong_step_at, pong_frame_at;
static uint8_t screen;
static bool boot_pending = true;
static uint32_t boot_started;
static bool boot_presented;
static uint32_t task_refresh;
static uint32_t render_dispatches[2];
static bool render_led_paused;
static bool held;
static uint32_t last_input;
static LineDecoder decoder;
static uint8_t sequence;
static uint8_t wire[LINE_WIRE_MAX];
static uint8_t wire_size, wire_cursor;
static LineCalc render_calc;
static uint32_t render_signature;
static uint8_t render_screen;
static uint8_t rendered_ops;
static uint16_t frame_id;
static uint32_t sent_at;
static uint8_t batch;
static bool active, hello_pending, awaiting_ack, dirty, rendering;
static const char keys[] PROGMEM = "789/456*123-0.=+";

#define LABEL(x, y, color, text) line_draw_text(list, x, y, color, PSTR(text), true)

static char hex_digit(uint8_t digit)
{
    return digit < 10 ? (char)('0' + digit) : (char)('A' + digit - 10);
}

static void paint_system(DrawList *list)
{
    char number[6];
    char signature[9] = "00 00 00";
    for (uint8_t i = 0; i < 3; ++i) {
        const uint8_t value = (uint8_t)(render_signature >> ((2 - i) * 8));
        signature[3 * i] = hex_digit(value >> 4);
        signature[3 * i + 1] = hex_digit(value & 0x0f);
    }

    const bool known = render_signature == UINT32_C(0x1e950f);
    const uint16_t sram = (uint16_t)(uintptr_t)&__bss_end - (uint16_t)(uintptr_t)&__data_start;
    const uint16_t flash = (uint16_t)(uintptr_t)&_etext +
        ((uint16_t)(uintptr_t)&__data_end - (uint16_t)(uintptr_t)&__data_start);

    LABEL(19, 43, ACCENT, "COMPONENTES");
    LABEL(19, 57, TEXT, "Firma MCU");
    line_draw_text(list, 115, 57, ACCENT, signature, false);
    LABEL(173, 57, MUTED, "Leida del chip");
    LABEL(19, 70, TEXT, "Procesador");
    if (known) LABEL(115, 70, MUTED, "ATmega328P / AVR");
    else LABEL(115, 70, MUTED, "Firma no reconocida");
    LABEL(19, 83, TEXT, "Reloj del perfil");
    LABEL(115, 83, MUTED, "16 MHz nominal");
    LABEL(19, 96, TEXT, "RAM estatica");
    line_draw_text(list, 115, 96, MUTED, utoa(sram, number, 10), false);
    if (known) LABEL(151, 96, MUTED, "/ 2048 B del modelo");
    else LABEL(151, 96, MUTED, "B del firmware");
    LABEL(19, 109, TEXT, "Flash programa");
    line_draw_text(list, 115, 109, MUTED, utoa(flash, number, 10), false);
    if (known) LABEL(151, 109, MUTED, "/ 32768 B del modelo");
    else LABEL(151, 109, MUTED, "B del firmware");
    if (known) {
        LABEL(19, 122, TEXT, "EEPROM");
        LABEL(115, 122, MUTED, "1024 B del modelo");
    }
    LABEL(19, 135, TEXT, "Tope perfil Uno");
    LABEL(115, 135, MUTED, "32256 B con Optiboot");
    LABEL(19, 151, MUTED, "La RAM estatica no incluye la pila.");
}

static void paint_calculator(DrawList *list)
{
    char number[12];
    line_calc_format(&render_calc, number);
    line_draw_rect(list, 19, 42, 173, 20, BG);
    line_draw_text(list, 25, 48, TEXT, number, false);
    if (render_calc.operation && !render_calc.error) {
        char operation[] = {render_calc.operation, 0};
        line_draw_text(list, 177, 48, ACCENT, operation, false);
    }
    for (uint8_t i = 0; i < 16; ++i) {
        const uint16_t x = 19 + (i % 4) * 44;
        const uint16_t y = 68 + (i / 4) * 22;
        char key[] = {(char)pgm_read_byte(keys + i), 0};
        line_draw_rect(list, x, y, 41, 19, key[0] == '=' ? ACCENT : BUTTON);
        line_draw_text(list, x + 17, y + 5, key[0] == '=' ? BG : TEXT, key, false);
    }
    line_draw_rect(list, 207, 68, 85, 19, BUTTON);
    LABEL(214, 73, TEXT, "Borrar [C]");
    line_draw_rect(list, 207, 90, 85, 19, BUTTON);
    LABEL(214, 95, TEXT, "Signo +/-");
    if (render_calc.error == '/') LABEL(207, 116, ACCENT, "Division por 0");
    else if (render_calc.error) LABEL(207, 116, ACCENT, "Fuera de rango");
    else LABEL(207, 116, MUTED, "3 decimales");
}

static void paint_tasks(DrawList *list)
{
    char count[11];
    LABEL(19, 44, ACCENT, "ADMINISTRADOR DE TAREAS");
    LABEL(19, 65, MUTED, "Tarea");
    LABEL(127, 65, MUTED, "Estado");
    LABEL(225, 65, MUTED, "Ejecuciones");
    LABEL(19, 86, TEXT, "LED D13");
    if (render_led_paused) LABEL(127, 86, MUTED, "Pausada");
    else LABEL(127, 86, TEXT, "Activa");
    line_draw_text(list, 225, 86, TEXT, ultoa(render_dispatches[0], count, 10), false);
    LABEL(19, 105, TEXT, "Escritorio USB");
    LABEL(127, 105, TEXT, "Activa");
    line_draw_text(list, 225, 105, TEXT, ultoa(render_dispatches[1], count, 10), false);
    line_draw_rect(list, 19, 129, 110, 23, BUTTON);
    if (render_led_paused) LABEL(26, 136, ACCENT, "Reanudar LED");
    else LABEL(26, 136, ACCENT, "Pausar LED");
}

static void paint_pong(DrawList *list)
{
    const LinePongFrame *game = &render_pong;
    char digit[4];
    LABEL(14, 37, TEXT, "LINE PONG");
    digit[0] = (char)('0' + game->player_score);
    digit[1] = 0;
    line_draw_text(list, 122, 37, ACCENT, digit, false);
    LABEL(149, 37, MUTED, ":");
    digit[0] = (char)('0' + game->rival_score);
    line_draw_text(list, 169, 37, TEXT, digit, false);
    LABEL(207, 37, TEXT, "SPORT AI");
    if (game->mode == LINE_PONG_PLAY) {
        char action[] = {game->rival_action == SPORT_UP ? '^' : game->rival_action == SPORT_DOWN ? 'v' : '-', 0};
        line_draw_text(list, 191, 37, ACCENT, action, false);
    }
    if (game->prediction) {
        LABEL(266, 37, MUTED, "Y");
        line_draw_text(list, 278, 37, ACCENT, utoa(game->prediction, digit, 10), false);
    }

    line_draw_rect(list, 12, 52, 296, 102, BG);
    line_draw_rect(list, 12, 52, 296, 1, BUTTON);
    line_draw_rect(list, 12, 153, 296, 1, BUTTON);
    line_draw_rect(list, 159, 53, 1, 100, BUTTON);
    line_draw_rect(list, LINE_PONG_LEFT - 4, game->player_y - LINE_PONG_HALF,
                   4, LINE_PONG_HALF * 2 + 1, ACCENT);
    line_draw_rect(list, LINE_PONG_RIGHT, game->rival_y - LINE_PONG_HALF,
                   4, LINE_PONG_HALF * 2 + 1, TEXT);
    line_draw_rect(list, game->ball_x - 1, game->ball_y - 1, 3, 3, TEXT);

    if (game->mode != LINE_PONG_PLAY) {
        line_draw_rect(list, 91, 85, 138, 38, PANEL);
        if (game->mode == LINE_PONG_PAUSED) LABEL(105, 94, ACCENT, "PAUSA");
        else if (game->mode == LINE_PONG_COMPLETE) {
            if (game->player_score == LINE_PONG_WIN) LABEL(105, 94, ACCENT, "GANASTE");
            else LABEL(105, 94, ACCENT, "GANO SPORT AI");
        } else LABEL(105, 94, ACCENT, "LISTO PARA SACAR");
        LABEL(105, 109, TEXT, "Espacio o clic");
    }
    if (game->analog) LABEL(10, 168, MUTED, "Pot en A0 | Espacio: pausa | P: teclado");
    else LABEL(10, 168, MUTED, "W/S o clic | Espacio: pausa | P: pot A0");
}

static void paint_menu(DrawList *list)
{
    LABEL(19, 44, ACCENT, "MENU LINE OS");
    for (uint8_t row = 0; row < 4; ++row) {
        line_draw_rect(list, 19, 62 + row * 23, 155, 20, BUTTON);
    }
    LABEL(27, 68, TEXT, "Escritorio");
    LABEL(27, 91, TEXT, "Componentes");
    LABEL(27, 114, TEXT, "Calculadora");
    LABEL(27, 137, TEXT, "Tareas");
    line_draw_rect(list, 187, 62, 113, 43, BUTTON);
    LABEL(197, 72, ACCENT, "Line Pong");
    LABEL(197, 87, MUTED, "Sport AI");
}

static void paint(DrawList *list)
{
    line_draw_clear(list, BG);
    if (render_screen == BOOT) {
        line_draw_rect(list, 0, 0, 320, 7, ACCENT);
        line_draw_rect(list, 33, 49, 11, 3, TEXT);
        line_draw_rect(list, 55, 49, 8, 3, TEXT);
        line_draw_rect(list, 65, 49, 3, 3, ACCENT);
        for (uint8_t row = 0; row < 7; ++row) {
            line_draw_rect(list, 35 + 2 * row, 55 + 3 * row, 5, 3, TEXT);
            line_draw_rect(list, 59 - 2 * row, 55 + 3 * row, 5, 3, TEXT);
        }
        LABEL(81, 54, ACCENT, "LINE OS");
        LABEL(81, 73, TEXT, "GALAN INDUSTRIES");
        line_draw_rect(list, 32, 118, 256, 1, BUTTON);
        LABEL(32, 133, MUTED, "Iniciando escritorio");
        LABEL(32, 152, MUTED, "LINE KERNEL / ATmega328P");
        return;
    }
    line_draw_rect(list, 0, 0, 320, 27, PANEL);
    LABEL(10, 9, ACCENT, "LINE OS");
    line_draw_rect(list, 82, 4, 50, 19, BUTTON);
    LABEL(92, 9, render_screen == MENU ? ACCENT : TEXT, "Menu");
    LABEL(143, 9, render_screen == SYSTEM ? ACCENT : MUTED, "Componentes");
    LABEL(229, 9, render_screen == CALCULATOR ? ACCENT : MUTED, "Calculadora");
    line_draw_rect(list, 9, 34, 302, 130, PANEL);

    if (render_screen == PONG) {
        paint_pong(list);
        return;
    }
    if (render_screen == SYSTEM) paint_system(list);
    else if (render_screen == CALCULATOR) paint_calculator(list);
    else if (render_screen == TASKS) paint_tasks(list);
    else if (render_screen == MENU) paint_menu(list);
    else {
        LABEL(19, 47, ACCENT, "Line OS Micro");
        LABEL(19, 66, TEXT, "Escritorio en Arduino Uno");
        line_draw_rect(list, 19, 91, 90, 42, BUTTON);
        LABEL(25, 101, TEXT, "Componentes");
        LABEL(25, 116, MUTED, "CPU / RAM");
        line_draw_rect(list, 115, 91, 90, 42, BUTTON);
        LABEL(122, 101, TEXT, "Calculadora");
        LABEL(122, 116, MUTED, "Numeros");
        line_draw_rect(list, 211, 91, 90, 42, BUTTON);
        LABEL(219, 101, TEXT, "Tareas");
        LABEL(219, 116, MUTED, "Line Kernel");
        line_draw_rect(list, 19, 138, 282, 21, BUTTON);
        LABEL(27, 145, ACCENT, "Jugar Line Pong con Sport AI");
    }
    LABEL(10, 168, MUTED, "LINE KERNEL   |   UNO R3");
}

static void click(LineKernel *kernel, uint16_t x, uint16_t y, uint32_t now)
{
    const uint8_t previous = screen;
    if (y < 27 && x >= 83 && x < 305) {
        if (x < 137) screen = screen == MENU ? HOME : MENU;
        else screen = x < 222 ? SYSTEM : CALCULATOR;
    } else if (screen == HOME && y >= 91 && y < 133) {
        if (x >= 19 && x < 109) screen = SYSTEM;
        if (x >= 115 && x < 205) screen = CALCULATOR;
        if (x >= 211 && x < 301) screen = TASKS;
    } else if ((screen == HOME && x >= 19 && x < 301 && y >= 138 && y < 159) ||
               (screen == MENU && x >= 187 && x < 300 && y >= 62 && y < 105)) {
        screen = PONG;
        if (!pong.frame.player_y) line_pong_reset(&pong);
        pong_step_at = now;
    } else if (screen == PONG && x >= 12 && x < 308 && y >= 52 && y < 154) {
        if (pong.frame.mode != LINE_PONG_PLAY && x >= 91 && x < 229 && y >= 85 && y < 123) {
            line_pong_toggle(&pong, now);
        } else if (!pong.frame.analog) {
            line_pong_target(&pong, (int16_t)y);
        }
        dirty = true;
    } else if (screen == MENU && x >= 19 && x < 174 && y >= 62 && y < 151) {
        const uint8_t row = (uint8_t)((y - 62) / 23);
        if ((y - 62) % 23 < 20) screen = row == 3 ? TASKS : row;
    } else if (screen == TASKS && x >= 19 && x < 129 && y >= 129 && y < 152) {
        const LineTask *led = line_kernel_task(kernel, LED_TASK_ID);
        if (led) dirty |= line_kernel_set_paused(kernel, LED_TASK_ID, !led->paused);
    } else if (screen == CALCULATOR && y >= 68 && y < 153) {
        if (x >= 19 && x < 192 && (x - 19) % 44 < 41 && (y - 68) % 22 < 19) {
            const uint8_t index = (uint8_t)(((y - 68) / 22) * 4 + (x - 19) / 44);
            dirty |= line_calc_key(&calc, (char)pgm_read_byte(keys + index));
        } else if (x >= 207 && x < 292) {
            if (y < 87) dirty |= line_calc_key(&calc, 'C');
            if (y >= 90 && y < 109) dirty |= line_calc_key(&calc, '~');
        }
    }
    if (previous == PONG && screen != PONG && pong.frame.mode == LINE_PONG_PLAY) {
        line_pong_toggle(&pong, now);
    }
    dirty |= previous != screen;
}

static void receive(LineKernel *kernel, const LinePacket *packet, uint32_t now)
{
    if ((packet->type == LINE_HELLO || packet->type == LINE_RESYNC) && packet->length == 0) {
        if (boot_pending) {
            boot_pending = false;
            screen = BOOT;
        }
        active = true;
        hello_pending = true;
        awaiting_ack = false;
        held = false;
        rendering = false;
        dirty = true;
    } else if (packet->type == LINE_FRAME_ACK && packet->length == 2 &&
               awaiting_ack && line_get16(packet->payload) == frame_id) {
        awaiting_ack = false;
        if (screen == BOOT && !boot_presented) {
            boot_presented = true;
            boot_started = now;
        }
    } else if (active && screen != BOOT && packet->type == LINE_INPUT && packet->length == 7) {
        const bool pressed = (packet->payload[2] & 1u) != 0;
        if (pressed && !held) click(kernel, line_get16(packet->payload + 3), line_get16(packet->payload + 5), now);
        held = pressed;
        last_input = now;
    } else if (active && screen != BOOT && packet->type == LINE_CONSOLE_IN && packet->length == 1) {
        const char key = (char)packet->payload[0];
        if (key == 27 && screen != HOME) {
            if (screen == PONG && pong.frame.mode == LINE_PONG_PLAY) line_pong_toggle(&pong, now);
            screen = HOME;
            dirty = true;
        } else if (screen == CALCULATOR) {
            dirty |= line_calc_key(&calc, key);
        } else if (screen == PONG) {
            if (key == ' ' || key == '=') {
                line_pong_toggle(&pong, now);
                dirty = true;
            } else if (key == 'p' || key == 'P') {
                pong.frame.analog = !pong.frame.analog;
                line_pong_target(&pong, pong.frame.player_y);
                dirty = true;
            } else if (!pong.frame.analog && (key == 'w' || key == 'W' || key == 's' || key == 'S')) {
                const int8_t amount = key == 'w' || key == 'W' ? -14 : 14;
                line_pong_target(&pong, (int16_t)pong.player_target + amount);
            }
        }
    }
}

void line_desktop_tick(void *context, uint32_t now)
{
    LineKernel *kernel = context;
    LinePacket packet;
    uint8_t byte;
    for (uint8_t budget = 32; budget && line_hal_uart_try_read(&byte); --budget) {
        if (line_decode_byte(&decoder, byte, &packet)) receive(kernel, &packet, now);
    }

    if (screen == BOOT && boot_presented && now - boot_started >= 850) {
        screen = HOME;
        dirty = true;
    }
    if (active && screen == TASKS && now - task_refresh >= 1000) {
        task_refresh = now;
        dirty = true;
    }
    if (screen == PONG && now - pong_step_at >= 16) {
        pong_step_at = now;
        if (pong.frame.analog) {
            uint16_t sample;
            if (line_hal_adc_a0(&sample)) {
                const uint8_t range = SPORT_Y_MAX - SPORT_Y_MIN - 2 * LINE_PONG_HALF;
                line_pong_target(&pong, SPORT_Y_MIN + LINE_PONG_HALF + (((uint32_t)sample * range + 512u) >> 10));
            }
        }
        dirty |= line_pong_step(&pong);
    }
    if (held && now - last_input >= 500) held = false;
    if (awaiting_ack && now - sent_at >= 500) {
        active = false;
        awaiting_ack = false;
    }
    if (wire_cursor != wire_size || !active) return;

    if (hello_pending) {
        hello_pending = false;
        packet.type = LINE_HELLO_ACK;
        packet.length = 4;
        line_put16(packet.payload, LINE_WIDTH);
        line_put16(packet.payload + 2, LINE_HEIGHT);
    } else if (!awaiting_ack) {
        if (!rendering) {
            if (!dirty || (screen == PONG && now - pong_frame_at < 32)) return;
            dirty = false;
            render_screen = screen;
            render_calc = calc;
            if (screen == PONG) {
                render_pong = pong.frame;
                pong_frame_at = now;
            }
            if (screen == SYSTEM) render_signature = line_hal_mcu_signature();
            if (screen == TASKS) {
                const LineTask *led = line_kernel_task(kernel, LED_TASK_ID);
                const LineTask *desktop = line_kernel_task(kernel, DESKTOP_TASK_ID);
                render_dispatches[0] = led ? led->dispatches : 0;
                render_dispatches[1] = desktop ? desktop->dispatches : 0;
                render_led_paused = led && led->paused;
                task_refresh = now;
            }
            rendering = true;
            rendered_ops = 0;
            batch = 0;
            ++frame_id;
        }
        packet.type = LINE_DRAW;
        packet.length = 4;
        line_put16(packet.payload, frame_id);
        packet.payload[2] = batch++;
        packet.payload[3] = rendered_ops == 0 ? LINE_START | LINE_FULL : 0;
        DrawList list = {.packet = &packet, .skip = rendered_ops};
        paint(&list);
        rendered_ops += list.emitted;
        if (!list.more) {
            packet.payload[3] |= LINE_END;
            rendering = false;
            awaiting_ack = true;
            sent_at = now;
        }
    } else {
        return;
    }
    wire_cursor = 0;
    wire_size = line_encode(wire, &packet, sequence++);
}

void line_desktop_send(void)
{
    if (wire_cursor < wire_size && line_hal_uart_try_write(wire[wire_cursor])) ++wire_cursor;
}
