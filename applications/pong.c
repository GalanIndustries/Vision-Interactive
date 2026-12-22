#include "pong.h"

enum {
    CENTER = (SPORT_Y_MIN + SPORT_Y_MAX) / 2,
    PADDLE_MIN = SPORT_Y_MIN + LINE_PONG_HALF,
    PADDLE_MAX = SPORT_Y_MAX - LINE_PONG_HALF,
    BALL_SPEED = 4
};

_Static_assert((LINE_PONG_RIGHT - LINE_PONG_LEFT + BALL_SPEED - 1) / BALL_SPEED <= SPORT_MAX_FLIGHT,
               "flight must stay in Sport AI's trained domain");

static int16_t clamp(int16_t value, int16_t low, int16_t high)
{
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

static uint8_t approach(uint8_t position, uint8_t target, int8_t speed)
{
    return (uint8_t)(position + clamp((int16_t)target - position, -speed, speed));
}

static void center_ball(LinePong *game)
{
    game->frame.ball_x = 160;
    game->frame.ball_y = CENTER;
    game->frame.prediction = 0;
    game->frame.rival_action = SPORT_HOLD;
    game->reaction = 0;
}

void line_pong_reset(LinePong *game)
{
    const bool analog = game->frame.analog;
    *game = (LinePong){0};
    game->frame.analog = analog;
    game->frame.player_y = game->frame.rival_y = CENTER;
    game->player_target = CENTER;
    game->human_mean_q4 = CENTER * 16;
    center_ball(game);
}

void line_pong_toggle(LinePong *game, uint32_t now)
{
    LinePongFrame *frame = &game->frame;
    if (frame->mode == LINE_PONG_PLAY) {
        frame->mode = LINE_PONG_PAUSED;
        return;
    }
    if (frame->mode == LINE_PONG_PAUSED) {
        frame->mode = LINE_PONG_PLAY;
        return;
    }
    if (frame->mode == LINE_PONG_COMPLETE) {
        line_pong_reset(game);
    }
    const uint8_t points = frame->player_score + frame->rival_score;
    game->vx = (points & 1u) ? -BALL_SPEED : BALL_SPEED;
    game->vy = (int8_t)(1 + (now % 3u));
    if ((now / 4u) & 1u) game->vy = -game->vy;
    frame->mode = LINE_PONG_PLAY;
}

void line_pong_target(LinePong *game, int16_t target)
{
    game->player_target = (uint8_t)clamp(target, PADDLE_MIN, PADDLE_MAX);
}

static void update_rival(LinePong *game)
{
    LinePongFrame *frame = &game->frame;
    const uint8_t speed = frame->player_score > frame->rival_score + 1u ? 3 : 2;
    if (!game->reaction) {
        game->reaction = 2;
        SportSituation situation = {
            .intercept = CENTER,
            .paddle_y = frame->rival_y,
            .opponent_y = CENTER,
            .speed = speed
        };
        if (game->vx > 0) {
            situation.ticks = (uint8_t)((LINE_PONG_RIGHT - frame->ball_x + BALL_SPEED - 1) / BALL_SPEED);
            situation.velocity_y = game->vy;
            situation.intercept = sport_intercept(frame->ball_y, game->vy, situation.ticks);
            situation.opponent_y = (uint8_t)(game->human_mean_q4 / 16u);
            frame->prediction = situation.intercept;
        } else {
            frame->prediction = 0;
        }
        frame->rival_action = sport_action(&situation);
    } else {
        --game->reaction;
    }

    const int16_t next = (int16_t)frame->rival_y + frame->rival_action * (int16_t)speed;
    frame->rival_y = (uint8_t)clamp(next, PADDLE_MIN, PADDLE_MAX);
}

static void score_point(LinePong *game, uint8_t *score)
{
    ++*score;
    game->frame.mode = *score == LINE_PONG_WIN ? LINE_PONG_COMPLETE : LINE_PONG_SERVE;
    center_ball(game);
}

static void bounce_paddle(LinePong *game, uint16_t x, int16_t offset)
{
    game->frame.ball_x = x;
    game->vx = -game->vx;
    const int8_t angle = (int8_t)clamp(offset / 3, -3, 3);
    if (angle) game->vy = angle;
    else game->vy = game->vy < 0 ? -1 : 1;
    game->reaction = 0;
}

bool line_pong_step(LinePong *game)
{
    LinePongFrame *frame = &game->frame;
    if (frame->mode == LINE_PONG_PAUSED || frame->mode == LINE_PONG_COMPLETE) return false;
    const uint8_t previous = frame->player_y;
    frame->player_y = approach(frame->player_y, game->player_target, 4);
    if (frame->mode != LINE_PONG_PLAY) return frame->player_y != previous;

    const int16_t sample = (int16_t)frame->player_y * 16;
    game->human_mean_q4 += (sample - (int16_t)game->human_mean_q4) / 16;
    update_rival(game);

    const int16_t ball_x = (int16_t)frame->ball_x + game->vx;
    int16_t ball_y = (int16_t)frame->ball_y + game->vy;
    if (ball_y < SPORT_Y_MIN) {
        ball_y = 2 * SPORT_Y_MIN - ball_y;
        game->vy = -game->vy;
    } else if (ball_y > SPORT_Y_MAX) {
        ball_y = 2 * SPORT_Y_MAX - ball_y;
        game->vy = -game->vy;
    }
    frame->ball_x = (uint16_t)ball_x;
    frame->ball_y = (uint8_t)ball_y;

    if (game->vx > 0 && ball_x >= LINE_PONG_RIGHT) {
        const int16_t offset = ball_y - frame->rival_y;
        if (offset >= -LINE_PONG_HALF - 1 && offset <= LINE_PONG_HALF + 1) {
            bounce_paddle(game, LINE_PONG_RIGHT, offset);
        } else {
            score_point(game, &frame->player_score);
        }
    } else if (game->vx < 0 && ball_x <= LINE_PONG_LEFT) {
        const int16_t offset = ball_y - frame->player_y;
        if (offset >= -LINE_PONG_HALF - 1 && offset <= LINE_PONG_HALF + 1) {
            bounce_paddle(game, LINE_PONG_LEFT, offset);
        } else {
            score_point(game, &frame->rival_score);
        }
    }
    return true;
}
