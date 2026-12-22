#include "desktop.h"
#include "hal.h"
#include "scheduler.h"


static LineKernel kernel;
static bool led_on;

static void heartbeat(void *context, uint32_t now)
{
    (void)now;
    bool *on = context;
    *on = !*on;
    line_hal_led(*on);
}

int main(void)
{
    line_hal_init();
    line_kernel_init(&kernel, line_hal_millis);
    line_kernel_register(&kernel, heartbeat, &led_on, 500);
    line_kernel_register(&kernel, line_desktop_tick, &kernel, 1);

    for (;;) {
        line_kernel_poll(&kernel);
        line_desktop_send();
    }
}
