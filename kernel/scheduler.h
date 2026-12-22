#ifndef LINE_SCHEDULER_H
#define LINE_SCHEDULER_H

#include <stdbool.h>
#include <stdint.h>

#define LINE_TASK_CAPACITY 4u

typedef void (*LineTaskStep)(void *context, uint32_t now_ms);
typedef uint32_t (*LineClock)(void);

typedef struct {
    LineTaskStep step;
    void *context;
    uint32_t deadline_ms;
    uint32_t period_ms;
    uint32_t dispatches;
    bool paused;
} LineTask;

typedef struct {
    LineTask tasks[LINE_TASK_CAPACITY];
    LineClock clock;
    uint8_t count;
} LineKernel;

void line_kernel_init(LineKernel *kernel, LineClock clock);
/* IDs start at 1. Zero means rejected. Tasks are ready on registration. */
uint8_t line_kernel_register(LineKernel *kernel, LineTaskStep step,
                             void *context, uint32_t period_ms);
const LineTask *line_kernel_task(const LineKernel *kernel, uint8_t id);
bool line_kernel_set_paused(LineKernel *kernel, uint8_t id, bool paused);
void line_kernel_poll(LineKernel *kernel);

#endif
