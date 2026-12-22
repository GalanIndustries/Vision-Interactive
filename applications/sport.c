#include "sport.h"
#include "sport_policy.h"

#ifdef __AVR__
#include <avr/pgmspace.h>
#define SPORT_STORAGE PROGMEM
#define SPORT_READ_I8(p) ((int8_t)pgm_read_byte(p))
#define SPORT_READ_I16(p) ((int16_t)pgm_read_word(p))
#else
#define SPORT_STORAGE
#define SPORT_READ_I8(p) (*(p))
#define SPORT_READ_I16(p) (*(p))
#endif

#include "sport_weights.h"
#include "sport_policy_weights.h"

uint8_t sport_intercept(uint8_t ball_y, int8_t velocity_y, uint8_t ticks)
{
    const int16_t unfolded = (int16_t)ball_y - SPORT_Y_MIN + (int16_t)velocity_y * ticks;
    int32_t output = SPORT_BIAS;
    for (uint8_t i = 0; i < SPORT_HIDDEN; ++i) {
        const int16_t sum = unfolded + SPORT_READ_I16(&sport_hidden_bias[i]);
        if (sum > 0) output += (int32_t)sum * SPORT_READ_I8(&sport_output_weights[i]);
    }
    if (output <= 0) return SPORT_Y_MIN;
    const int16_t height = (int16_t)((output + SPORT_SCALE / 2) / SPORT_SCALE);
    if (height >= SPORT_Y_MAX - SPORT_Y_MIN) return SPORT_Y_MAX;
    return (uint8_t)(SPORT_Y_MIN + height);
}

int8_t sport_action(const SportSituation *situation)
{
    int8_t input[SPORT_POLICY_INPUTS];
    uint8_t hidden[SPORT_POLICY_HIDDEN];
    sport_policy_features(situation, input);

    for (uint8_t i = 0; i < SPORT_POLICY_HIDDEN; ++i) {
        int32_t sum = SPORT_READ_I16(&sport_policy_b1[i]);
        for (uint8_t j = 0; j < SPORT_POLICY_INPUTS; ++j) {
            sum += (int16_t)SPORT_READ_I8(&sport_policy_w1[i][j]) * input[j];
        }
        hidden[i] = sum > 0 ? (uint8_t)(sum / SPORT_POLICY_DIVISOR) : 0;
    }
    int32_t scores[SPORT_POLICY_ACTIONS];
    for (uint8_t i = 0; i < SPORT_POLICY_ACTIONS; ++i) {
        int32_t sum = SPORT_READ_I16(&sport_policy_b2[i]);
        for (uint8_t j = 0; j < SPORT_POLICY_HIDDEN; ++j) {
            sum += (int16_t)SPORT_READ_I8(&sport_policy_w2[i][j]) * hidden[j];
        }
        scores[i] = sum;
    }
    uint8_t best = 1;
    if (scores[0] > scores[best]) best = 0;
    if (scores[2] > scores[best]) best = 2;
    return (int8_t)(best - 1);
}
