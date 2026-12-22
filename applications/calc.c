#include "calc.h"

#define SCALE 1000L
#define MAX_VALUE 999999999L

static bool evaluate(LineCalc *calc)
{
    const int32_t left = calc->left;
    const int32_t right = calc->value;
    int64_t result;
    switch (calc->operation) {
    case '+': result = (int64_t)left + right; break;
    case '-': result = (int64_t)left - right; break;
    case '*': result = (int64_t)left * right / SCALE; break;
    case '/':
        if (right == 0) {
            calc->error = '/';
            return false;
        }
        result = (int64_t)left * SCALE / right;
        break;
    default: return true;
    }
    if (result > MAX_VALUE || result < -MAX_VALUE) {
        calc->error = '!';
        return false;
    }
    calc->value = (int32_t)result;
    calc->negative = result < 0;
    return true;
}

bool line_calc_key(LineCalc *calc, char key)
{
    if (key == 'c' || key == 'C') {
        *calc = (LineCalc){0};
        return true;
    }
    if (key == '+' || key == '-' || key == '*' || key == '/' || key == '=') {
        if (calc->error) return false;
        if (!calc->replace && !evaluate(calc)) return true;
        calc->left = calc->value;
        calc->operation = key == '=' ? 0 : key;
        calc->replace = true;
        calc->decimal = false;
        calc->fraction = 0;
        return true;
    }
    if (key != '.' && key != '~' && (key < '0' || key > '9')) return false;
    if (calc->error) *calc = (LineCalc){0};
    if (calc->replace && key == '~' && !calc->operation) {
        calc->value = -calc->value;
        calc->negative = calc->value < 0;
        return true;
    }
    if (calc->replace) {
        calc->value = 0;
        calc->replace = false;
        calc->negative = false;
    }

    if (key == '~') {
        calc->negative = !calc->negative;
        calc->value = -calc->value;
    } else if (key == '.') {
        calc->decimal = true;
    } else {
        const uint8_t digit = (uint8_t)(key - '0');
        int32_t magnitude = calc->negative ? -calc->value : calc->value;
        if (calc->decimal) {
            if (calc->fraction == 3) return false;
            const int16_t unit = calc->fraction == 0 ? 100 : calc->fraction == 1 ? 10 : 1;
            magnitude += (int32_t)digit * unit;
            ++calc->fraction;
        } else {
            if (magnitude >= 100000000L) return false;
            magnitude = magnitude * 10 + (int32_t)digit * SCALE;
        }
        calc->value = calc->negative ? -magnitude : magnitude;
    }
    return true;
}

void line_calc_format(const LineCalc *calc, char *text)
{
    if (calc->error) {
        *text++ = 'E';
        *text++ = calc->error;
        *text = 0;
        return;
    }
    int32_t magnitude = calc->value;
    if (calc->negative && (magnitude || !calc->replace)) {
        *text++ = '-';
        magnitude = -magnitude;
    }

    char reverse[6];
    uint8_t length = 0;
    uint32_t integer = (uint32_t)magnitude / SCALE;
    do {
        reverse[length++] = (char)('0' + integer % 10);
        integer /= 10;
    } while (integer);
    while (length) *text++ = reverse[--length];

    uint16_t fraction = (uint16_t)(magnitude % SCALE);
    uint8_t digits = calc->fraction;
    if (calc->replace && fraction) digits = fraction % 10 ? 3 : fraction % 100 ? 2 : 1;
    if (digits || calc->decimal) *text++ = '.';
    for (uint8_t i = 0; i < digits; ++i) {
        *text++ = (char)('0' + fraction / 100);
        fraction = (uint16_t)((fraction % 100) * 10);
    }
    *text = 0;
}
