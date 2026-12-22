#ifndef LINE_SPORT_H
#define LINE_SPORT_H

#include <stdint.h>

/* Ball center moves between these pixel coordinates. */
#define SPORT_Y_MIN 55
#define SPORT_Y_MAX 151
#define SPORT_MAX_FLIGHT 68

/* Model input is the free-flight vertical displacement and current height.
 * The network predicts the intercept after reflections at both walls. */
uint8_t sport_intercept(uint8_t ball_y, int8_t velocity_y, uint8_t ticks);

typedef struct {
    uint8_t intercept, paddle_y, opponent_y, ticks, speed;
    int8_t velocity_y;
} SportSituation;

enum { SPORT_UP = -1, SPORT_HOLD = 0, SPORT_DOWN = 1 };

int8_t sport_action(const SportSituation *situation);

#endif
