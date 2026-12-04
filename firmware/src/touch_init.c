#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(touch_init, CONFIG_ZMK_LOG_LEVEL);

// The CST816 touch controller has zephyr,deferred-init: its reset is 55 ms of
// waiting, which held up boot, and with it the first frame, while touch isn't
// needed until there is something on the screen to touch.
//
// This thread starts it after boot instead. It runs below the LVGL thread, so
// it gets the CPU while that thread waits on the display's SPI transfers, and
// touch is up a little after the first frame. Nothing that takes touch input
// (LVGL's pointer input, src/touchpad.c) needs the device to be ready first:
// both just receive its input events.

#define TOUCH_INIT_STACK_SIZE 1024
#define TOUCH_INIT_PRIORITY 10

static const struct device *const touch = DEVICE_DT_GET(DT_NODELABEL(cst816));

static void touch_init_thread(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    int err = device_init(touch);

    // -ENOENT: not deferred, so started at boot.
    if (err < 0 && !(err == -ENOENT && device_is_ready(touch))) {
        LOG_ERR("Touch controller %s didn't start (%d)", touch->name, err);
    }
}

K_THREAD_DEFINE(touch_init_tid, TOUCH_INIT_STACK_SIZE, touch_init_thread, NULL, NULL, NULL,
                TOUCH_INIT_PRIORITY, 0, 0);
