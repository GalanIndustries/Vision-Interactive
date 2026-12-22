#ifndef LINE_CALC_H
#define LINE_CALC_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int32_t value;
    int32_t left;
    uint8_t fraction;
    char operation;
    bool decimal;
    bool negative;
    bool replace;
    char error;
} LineCalc;

bool line_calc_key(LineCalc *calc, char key);
void line_calc_format(const LineCalc *calc, char *text);

#endif
