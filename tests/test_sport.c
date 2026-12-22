#include "pong.h"
#include "sport.h"

#include <assert.h>
#include <stdio.h>

static int bounce_steps(int height, int speed, unsigned ticks)
{
    for (unsigned step = 0; step < ticks; ++step) {
        height += speed;
        if (height < SPORT_Y_MIN) {
            height = 2 * SPORT_Y_MIN - height;
            speed = -speed;
        } else if (height > SPORT_Y_MAX) {
            height = 2 * SPORT_Y_MAX - height;
            speed = -speed;
        }
    }
    return height;
}

static bool catches(int ball_y, int velocity, int rival_y, bool neural)
{
    int16_t target = (int16_t)rival_y;
    int8_t action = SPORT_HOLD;
    const uint8_t flight = 50;
    const int actual = bounce_steps(ball_y, velocity, flight);
    for (uint8_t t = 0; t < flight; ++t) {
        if (t % 3 == 0) {
            int vy = velocity;
            int y = ball_y;
            for (unsigned step = 0; step < t; ++step) {
                y += vy;
                if (y < SPORT_Y_MIN) {
                    y = 2 * SPORT_Y_MIN - y;
                    vy = -vy;
                } else if (y > SPORT_Y_MAX) {
                    y = 2 * SPORT_Y_MAX - y;
                    vy = -vy;
                }
            }
            if (neural) {
                const SportSituation state = {
                    .intercept = sport_intercept((uint8_t)y, (int8_t)vy, (uint8_t)(flight - t)),
                    .paddle_y = (uint8_t)rival_y,
                    .opponent_y = (SPORT_Y_MIN + SPORT_Y_MAX) / 2,
                    .ticks = (uint8_t)(flight - t),
                    .speed = 2,
                    .velocity_y = (int8_t)vy
                };
                action = sport_action(&state);
            } else {
                target = y;
            }
        }
        const int delta = target - rival_y;
        rival_y += neural ? action * 2 : delta > 2 ? 2 : delta < -2 ? -2 : delta;
        if (rival_y < SPORT_Y_MIN + LINE_PONG_HALF) rival_y = SPORT_Y_MIN + LINE_PONG_HALF;
        if (rival_y > SPORT_Y_MAX - LINE_PONG_HALF) rival_y = SPORT_Y_MAX - LINE_PONG_HALF;
    }
    return actual - rival_y <= LINE_PONG_HALF + 1 && rival_y - actual <= LINE_PONG_HALF + 1;
}

int main(void)
{
    unsigned trajectories = 0;
    for (int y = SPORT_Y_MIN; y <= SPORT_Y_MAX; ++y) {
        for (int v = -3; v <= 3; ++v) {
            for (uint8_t t = 0; t <= SPORT_MAX_FLIGHT; ++t) {
                assert(sport_intercept((uint8_t)y, (int8_t)v, t) == bounce_steps(y, v, t));
                ++trajectories;
            }
        }
    }

    unsigned neural = 0, chasing = 0, attempts = 0;
    for (int y = SPORT_Y_MIN; y <= SPORT_Y_MAX; y += 4) {
        for (int v = -3; v <= 3; ++v) {
            for (int paddle = SPORT_Y_MIN + LINE_PONG_HALF; paddle <= SPORT_Y_MAX - LINE_PONG_HALF; paddle += 4) {
                neural += catches(y, v, paddle, true);
                chasing += catches(y, v, paddle, false);
                ++attempts;
            }
        }
    }
    assert(neural > chasing);

    const SportSituation above = {.intercept = 70, .paddle_y = 103, .opponent_y = 103, .ticks = 18, .speed = 2};
    const SportSituation level = {.intercept = 103, .paddle_y = 103, .opponent_y = 103, .ticks = 18, .speed = 2};
    const SportSituation below = {.intercept = 130, .paddle_y = 103, .opponent_y = 103, .ticks = 18, .speed = 2};
    assert(sport_action(&above) == SPORT_UP);
    assert(sport_action(&level) == SPORT_HOLD);
    assert(sport_action(&below) == SPORT_DOWN);

    // The ball forecast and rival paddle stay fixed in both cases.
    SportSituation tactical = {
        .intercept = 85, .paddle_y = 78, .opponent_y = 66, .ticks = 30, .speed = 2, .velocity_y = -3
    };
    assert(sport_action(&tactical) == SPORT_HOLD);
    tactical.opponent_y = 140;
    assert(sport_action(&tactical) == SPORT_DOWN);

    LinePong game = {0};
    line_pong_reset(&game);
    assert(game.frame.mode == LINE_PONG_SERVE);
    line_pong_toggle(&game, 0);
    assert(game.frame.mode == LINE_PONG_PLAY);
    const uint16_t before = game.frame.ball_x;
    assert(line_pong_step(&game));
    assert(game.frame.ball_x > before);
    assert(game.frame.prediction != 0);
    line_pong_toggle(&game, 25);
    assert(game.frame.mode == LINE_PONG_PAUSED);
    assert(!line_pong_step(&game));
    line_pong_toggle(&game, 50);
    assert(game.frame.mode == LINE_PONG_PLAY);

    /* A miss at the far edge scores and ends the match at seven. */
    game.frame.player_score = LINE_PONG_WIN - 1;
    game.frame.ball_x = LINE_PONG_RIGHT - 1;
    game.frame.ball_y = SPORT_Y_MIN;
    game.frame.rival_y = SPORT_Y_MAX - LINE_PONG_HALF;
    assert(line_pong_step(&game));
    assert(game.frame.mode == LINE_PONG_COMPLETE);
    assert(game.frame.player_score == LINE_PONG_WIN);
    line_pong_toggle(&game, 100);
    assert(game.frame.mode == LINE_PONG_PLAY && game.frame.player_score == 0);

    printf("%u projected trajectories, max error 0 pixels\n", trajectories);
    printf("Matched trajectory benchmark: Sport AI %u/%u; delayed direct tracker %u/%u\n",
           neural, attempts, chasing, attempts);
}
