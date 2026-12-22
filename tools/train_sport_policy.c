/* Train the Sport AI action network by imitation of a Pong rollout teacher. */
#include "sport_policy.h"
#include "pong.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    INPUTS = SPORT_POLICY_INPUTS,
    HIDDEN = SPORT_POLICY_HIDDEN,
    ACTIONS = SPORT_POLICY_ACTIONS,
    MIN_CENTER = SPORT_Y_MIN + LINE_PONG_HALF,
    MAX_CENTER = SPORT_Y_MAX - LINE_PONG_HALF
};

typedef struct {
    double w1[HIDDEN][INPUTS], b1[HIDDEN];
    double w2[ACTIONS][HIDDEN], b2[ACTIONS];
} Network;

typedef struct {
    int8_t w1[HIDDEN][INPUTS], w2[ACTIONS][HIDDEN];
    int16_t b1[HIDDEN], b2[ACTIONS];
    unsigned divisor;
} QuantizedNetwork;

static uint32_t rng = UINT32_C(0x91c70714);

static unsigned random_below(unsigned limit)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng % limit;
}

static int clamp(int value, int lower, int upper)
{
    if (value < lower) return lower;
    if (value > upper) return upper;
    return value;
}

static SportSituation sample(void)
{
    SportSituation state;
    state.intercept = (uint8_t)(SPORT_Y_MIN + random_below(SPORT_Y_MAX - SPORT_Y_MIN + 1));
    state.paddle_y = (uint8_t)(MIN_CENTER + random_below(MAX_CENTER - MIN_CENTER + 1));
    state.opponent_y = (uint8_t)(MIN_CENTER + random_below(MAX_CENTER - MIN_CENTER + 1));
    state.ticks = (uint8_t)(1 + random_below(SPORT_MAX_FLIGHT));
    state.velocity_y = (int8_t)((int)random_below(7) - 3);
    state.speed = (uint8_t)(2 + random_below(2));

    if (random_below(10) < 7) {
        const int nearby = (int)state.intercept + (int)random_below(29) - 14;
        state.paddle_y = (uint8_t)clamp(nearby, MIN_CENTER, MAX_CENTER);
    }
    if (random_below(10) == 0) {
        state.ticks = 0;
        state.intercept = SPORT_POLICY_CENTER;
        state.opponent_y = SPORT_POLICY_CENTER;
        state.velocity_y = 0;
    }
    return state;
}

static int outgoing_height(int height, int speed)
{
    for (unsigned t = 0; t < SPORT_MAX_FLIGHT; ++t) {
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

static unsigned teacher(const SportSituation *s)
{
    int target = clamp(s->intercept, MIN_CENTER, MAX_CENTER);
    int best = -1000;
    if (s->ticks) {
        /* Evaluate possible safe contact positions and their outgoing ball. */
        for (int offset = -6; offset <= 6; offset += 3) {
            const int center = s->intercept - offset;
            if (center < MIN_CENTER || center > MAX_CENTER) continue;
            const int speed = offset ? offset / 3 : (s->velocity_y < 0 ? -1 : 1);
            const int returned = outgoing_height(s->intercept, speed);
            const int reachable = s->ticks * s->speed;
            const int missing = abs(center - s->paddle_y) - reachable;
            const int score = abs(returned - s->opponent_y) - 8 * abs(offset) -
                              6 * (missing > 0 ? missing : 0);
            if (score > best) {
                best = score;
                target = center;
            }
        }
    }

    const int steps = s->ticks == 1 ? 1 : s->ticks == 2 ? 2 : 3;
    unsigned action = 1;
    int cost = abs(target - s->paddle_y);
    for (unsigned candidate = 0; candidate < ACTIONS; candidate += 2) {
        const int next = clamp(s->paddle_y + ((int)candidate - 1) * steps * s->speed,
                               MIN_CENTER, MAX_CENTER);
        const int distance = abs(target - next) + 1;
        if (distance < cost) {
            cost = distance;
            action = candidate;
        }
    }
    return action;
}

static void forward(const Network *net, const double x[INPUTS], double hidden[HIDDEN], double z[ACTIONS])
{
    for (unsigned i = 0; i < HIDDEN; ++i) {
        double sum = net->b1[i];
        for (unsigned j = 0; j < INPUTS; ++j) sum += net->w1[i][j] * x[j];
        hidden[i] = sum > 0 ? sum : 0;
    }
    for (unsigned i = 0; i < ACTIONS; ++i) {
        z[i] = net->b2[i];
        for (unsigned j = 0; j < HIDDEN; ++j) z[i] += net->w2[i][j] * hidden[j];
    }
}

static void fit_example(Network *net, const SportSituation *s, unsigned label, double rate)
{
    int8_t features[INPUTS];
    double x[INPUTS], h[HIDDEN], z[ACTIONS], delta[ACTIONS];
    sport_policy_features(s, features);
    for (unsigned i = 0; i < INPUTS; ++i) x[i] = (double)features[i] / SPORT_POLICY_INPUT_SCALE;
    forward(net, x, h, z);
    double maximum = fmax(z[0], fmax(z[1], z[2]));
    double denominator = 0;
    for (unsigned i = 0; i < ACTIONS; ++i) {
        delta[i] = exp(z[i] - maximum);
        denominator += delta[i];
    }
    for (unsigned i = 0; i < ACTIONS; ++i) delta[i] = (i == label) - delta[i] / denominator;
    for (unsigned j = 0; j < HIDDEN; ++j) {
        if (h[j] <= 0) continue;
        double gradient = 0;
        for (unsigned i = 0; i < ACTIONS; ++i) gradient += delta[i] * net->w2[i][j];
        for (unsigned i = 0; i < INPUTS; ++i) net->w1[j][i] += rate * gradient * x[i];
        net->b1[j] += rate * gradient;
    }
    for (unsigned i = 0; i < ACTIONS; ++i) {
        for (unsigned j = 0; j < HIDDEN; ++j) net->w2[i][j] += rate * delta[i] * h[j];
        net->b2[i] += rate * delta[i];
    }
}

static QuantizedNetwork quantize(const Network *net)
{
    QuantizedNetwork q;
    double max_w1 = 0, max_w2 = 0;
    for (unsigned i = 0; i < HIDDEN; ++i) {
        for (unsigned j = 0; j < INPUTS; ++j) max_w1 = fmax(max_w1, fabs(net->w1[i][j]));
    }
    for (unsigned i = 0; i < ACTIONS; ++i) {
        for (unsigned j = 0; j < HIDDEN; ++j) max_w2 = fmax(max_w2, fabs(net->w2[i][j]));
    }
    const double scale1 = 120 / max_w1, scale2 = 120 / max_w2;
    unsigned bound = 0;
    for (unsigned i = 0; i < HIDDEN; ++i) {
        q.b1[i] = (int16_t)lround(scale1 * SPORT_POLICY_INPUT_SCALE * net->b1[i]);
        unsigned sum = (unsigned)abs(q.b1[i]);
        for (unsigned j = 0; j < INPUTS; ++j) {
            q.w1[i][j] = (int8_t)lround(scale1 * net->w1[i][j]);
            sum += SPORT_POLICY_INPUT_SCALE * (unsigned)abs(q.w1[i][j]);
        }
        if (sum > bound) bound = sum;
    }
    q.divisor = 1;
    while (bound / q.divisor > 127) q.divisor *= 2;
    for (unsigned i = 0; i < ACTIONS; ++i) {
        q.b2[i] = (int16_t)lround(scale1 * scale2 * SPORT_POLICY_INPUT_SCALE * net->b2[i] / q.divisor);
        for (unsigned j = 0; j < HIDDEN; ++j) q.w2[i][j] = (int8_t)lround(scale2 * net->w2[i][j]);
    }
    return q;
}

static unsigned decide(const QuantizedNetwork *net, const SportSituation *s)
{
    int8_t x[INPUTS];
    int hidden[HIDDEN], scores[ACTIONS];
    sport_policy_features(s, x);
    for (unsigned i = 0; i < HIDDEN; ++i) {
        int sum = net->b1[i];
        for (unsigned j = 0; j < INPUTS; ++j) sum += net->w1[i][j] * x[j];
        hidden[i] = sum > 0 ? sum / (int)net->divisor : 0;
    }
    for (unsigned i = 0; i < ACTIONS; ++i) {
        scores[i] = net->b2[i];
        for (unsigned j = 0; j < HIDDEN; ++j) scores[i] += net->w2[i][j] * hidden[j];
    }
    unsigned result = 1;
    if (scores[0] > scores[result]) result = 0;
    if (scores[2] > scores[result]) result = 2;
    return result;
}

static void emit(FILE *out, const QuantizedNetwork *q)
{
    fputs("/* Generated by tools/train_sport_policy.c. Sport AI, Galan Industries. */\n", out);
    fprintf(out, "#define SPORT_POLICY_DIVISOR %uu\n", q->divisor);
    fputs("static const int8_t sport_policy_w1[SPORT_POLICY_HIDDEN][SPORT_POLICY_INPUTS] SPORT_STORAGE = {\n", out);
    for (unsigned i = 0; i < HIDDEN; ++i) {
        fputs("    {", out);
        for (unsigned j = 0; j < INPUTS; ++j) fprintf(out, "%s%d", j ? ", " : "", q->w1[i][j]);
        fputs("},\n", out);
    }
    fprintf(out, "};\nstatic const int16_t sport_policy_b1[SPORT_POLICY_HIDDEN] SPORT_STORAGE = {");
    for (unsigned i = 0; i < HIDDEN; ++i) fprintf(out, "%s%d", i ? ", " : "", q->b1[i]);
    fputs("};\nstatic const int8_t sport_policy_w2[SPORT_POLICY_ACTIONS][SPORT_POLICY_HIDDEN] SPORT_STORAGE = {\n", out);
    for (unsigned i = 0; i < ACTIONS; ++i) {
        fputs("    {", out);
        for (unsigned j = 0; j < HIDDEN; ++j) fprintf(out, "%s%d", j ? ", " : "", q->w2[i][j]);
        fputs("},\n", out);
    }
    fputs("};\nstatic const int16_t sport_policy_b2[SPORT_POLICY_ACTIONS] SPORT_STORAGE = {", out);
    for (unsigned i = 0; i < ACTIONS; ++i) fprintf(out, "%s%d", i ? ", " : "", q->b2[i]);
    fputs("};\n", out);
}

int main(void)
{
    Network net = {0};
    for (unsigned i = 0; i < HIDDEN; ++i) {
        net.b1[i] = 0.1;
        for (unsigned j = 0; j < INPUTS; ++j) net.w1[i][j] = ((int)random_below(401) - 200) / 500.0;
    }
    for (unsigned i = 0; i < ACTIONS; ++i) {
        for (unsigned j = 0; j < HIDDEN; ++j) net.w2[i][j] = ((int)random_below(401) - 200) / 500.0;
    }
    for (unsigned i = 0; i < 280000; ++i) {
        const SportSituation s = sample();
        const double rate = i < 80000 ? 0.018 : i < 190000 ? 0.009 : 0.003;
        fit_example(&net, &s, teacher(&s), rate);
    }
    const QuantizedNetwork quantized = quantize(&net);
    rng = UINT32_C(0xab61a29b);
    unsigned matches = 0;
    unsigned actions[ACTIONS] = {0};
    for (unsigned i = 0; i < 12000; ++i) {
        const SportSituation s = sample();
        const unsigned action = decide(&quantized, &s);
        ++actions[action];
        matches += action == teacher(&s);
    }
    fprintf(stderr, "INT8 policy: %u/12000 teacher matches; Up/Hold/Down: %u/%u/%u\n",
            matches, actions[0], actions[1], actions[2]);
    if (matches < 10200 || !actions[0] || !actions[1] || !actions[2]) return 1;
    emit(stdout, &quantized);
}
