#ifndef LINE_SPORT_POLICY_H
#define LINE_SPORT_POLICY_H

#include "sport.h"

enum { SPORT_POLICY_INPUTS = 6, SPORT_POLICY_HIDDEN = 8, SPORT_POLICY_ACTIONS = 3 };
enum { SPORT_POLICY_INPUT_SCALE = 64, SPORT_POLICY_CENTER = (SPORT_Y_MIN + SPORT_Y_MAX) / 2 };

static inline int8_t sport_bounded_feature(int16_t number)
{
    if (number < -SPORT_POLICY_INPUT_SCALE) return -SPORT_POLICY_INPUT_SCALE;
    if (number > SPORT_POLICY_INPUT_SCALE) return SPORT_POLICY_INPUT_SCALE;
    return (int8_t)number;
}

static inline void sport_policy_features(const SportSituation *s, int8_t x[SPORT_POLICY_INPUTS])
{
    x[0] = sport_bounded_feature((int16_t)s->intercept - s->paddle_y);
    x[1] = (int8_t)((int16_t)s->intercept - SPORT_POLICY_CENTER);
    x[2] = (int8_t)((int16_t)s->opponent_y - SPORT_POLICY_CENTER);
    x[3] = sport_bounded_feature(2 * (int16_t)s->ticks - SPORT_MAX_FLIGHT);
    x[4] = (int8_t)(16 * s->velocity_y);
    x[5] = s->speed == 3 ? 32 : -32;
}

#endif
