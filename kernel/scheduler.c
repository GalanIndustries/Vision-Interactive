#include "scheduler.h"

#include <stddef.h>

#define LINE_CLOCK_HALF_RANGE UINT32_C(2147483648)

void line_kernel_init(LineKernel *kernel, LineClock clock)
{
    *kernel = (LineKernel){.clock = clock};
}

uint8_t line_kernel_register(LineKernel *kernel, LineTaskStep step,
                             void *context, uint32_t period_ms)
{
    if (kernel->count == LINE_TASK_CAPACITY || step == NULL ||
        period_ms == 0 || period_ms >= LINE_CLOCK_HALF_RANGE) {
        return 0;
    }

    kernel->tasks[kernel->count] = (LineTask){
        .step = step,
        .context = context,
        .deadline_ms = kernel->clock(),
        .period_ms = period_ms,
    };
    return ++kernel->count;
}

const LineTask *line_kernel_task(const LineKernel *kernel, uint8_t id)
{
    return id > 0 && id <= kernel->count ? &kernel->tasks[id - 1] : NULL;
}

bool line_kernel_set_paused(LineKernel *kernel, uint8_t id, bool paused)
{
    if (!line_kernel_task(kernel, id)) return false;
    LineTask *task = &kernel->tasks[id - 1];
    if (task->paused && !paused) task->deadline_ms = kernel->clock();
    task->paused = paused;
    return true;
}

void line_kernel_poll(LineKernel *kernel)
{
    for (uint8_t i = 0; i < kernel->count; ++i) {
        LineTask *task = &kernel->tasks[i];
        if (task->paused) continue;
        const uint32_t now_ms = kernel->clock();
        if ((uint32_t)(now_ms - task->deadline_ms) < LINE_CLOCK_HALF_RANGE) {
            /* Rearm from dispatch time. Missed releases are coalesced. */
            task->deadline_ms = now_ms + task->period_ms;
            ++task->dispatches;
            task->step(task->context, now_ms);
        }
    }
}
