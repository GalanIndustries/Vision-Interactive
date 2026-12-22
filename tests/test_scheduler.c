#include "scheduler.h"

#include <assert.h>
#include <stddef.h>

static uint32_t now_ms;

static uint32_t clock_ms(void)
{
    return now_ms;
}

static void count_step(void *context, uint32_t now)
{
    assert(now == now_ms);
    ++*(unsigned *)context;
}

int main(void)
{
    LineKernel kernel;
    unsigned fast = 0;
    unsigned slow = 0;
    now_ms = UINT32_MAX - 1u;
    line_kernel_init(&kernel, clock_ms);
    assert(line_kernel_register(&kernel, NULL, &fast, 1) == 0);
    assert(line_kernel_register(&kernel, count_step, &fast, 0) == 0);
    assert(line_kernel_register(&kernel, count_step, &fast, UINT32_C(2147483648)) == 0);
    assert(line_kernel_register(&kernel, count_step, &fast, 2) == 1);
    assert(line_kernel_register(&kernel, count_step, &slow, 10) == 2);
    line_kernel_poll(&kernel);
    line_kernel_poll(&kernel);
    assert(fast == 1 && slow == 1);

    now_ms = UINT32_MAX;
    line_kernel_poll(&kernel);
    assert(fast == 1 && slow == 1);
    now_ms = 0;
    line_kernel_poll(&kernel);
    assert(fast == 2 && slow == 1);

    now_ms = 100;
    line_kernel_poll(&kernel);
    line_kernel_poll(&kernel);
    assert(fast == 3 && slow == 2);
    assert(line_kernel_register(&kernel, count_step, &fast, 1) == 3);
    assert(line_kernel_register(&kernel, count_step, &fast, 1) == 4);
    assert(line_kernel_register(&kernel, count_step, &fast, 1) == 0);
    line_kernel_poll(&kernel);
    assert(fast == 5 && slow == 2);
    assert(!line_kernel_set_paused(&kernel, 0, true));
    assert(!line_kernel_set_paused(&kernel, LINE_TASK_CAPACITY + 1, true));
    assert(line_kernel_set_paused(&kernel, 1, true));
    now_ms = 200;
    line_kernel_poll(&kernel);
    assert(line_kernel_task(&kernel, 1)->paused);
    assert(line_kernel_task(&kernel, 1)->dispatches == 3);
    assert(line_kernel_set_paused(&kernel, 1, false));
    line_kernel_poll(&kernel);
    assert(!line_kernel_task(&kernel, 1)->paused);
    assert(line_kernel_task(&kernel, 1)->dispatches == 4);
}
