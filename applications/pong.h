#ifndef LINE_PONG_H
#define LINE_PONG_H

#include "sport.h"

#include <stdbool.h>
#include <stdint.h>

enum { LINE_PONG_SERVE, LINE_PONG_PLAY, LINE_PONG_PAUSED, LINE_PONG_COMPLETE };
enum { LINE_PONG_LEFT = 25, LINE_PONG_RIGHT = 295, LINE_PONG_HALF = 11 };
#define LINE_PONG_WIN 7

typedef struct {
    uint16_t ball_x;
    uint8_t ball_y;
    uint8_t player_y, rival_y;
    uint8_t prediction;
    int8_t rival_action;
    uint8_t player_score, rival_score;
    uint8_t mode;
    bool analog;
} LinePongFrame;

typedef struct {
    LinePongFrame frame;
    uint16_t human_mean_q4;
    uint8_t player_target, reaction;
    int8_t vx, vy;
} LinePong;

void line_pong_reset(LinePong *game);
void line_pong_toggle(LinePong *game, uint32_t now);
void line_pong_target(LinePong *game, int16_t target);
bool line_pong_step(LinePong *game);

#endif
