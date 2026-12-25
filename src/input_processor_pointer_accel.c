/*
 * Pointer acceleration input processor for moNa2.
 *
 * Gain depends on how fast the ball is rolled:
 *   speed <= speed-low  -> min-factor (slow, precise)
 *   speed >= speed-high -> max-factor (fast, covers distance)
 *   in between          -> smooth ramp (smoothstep)
 * Only REL_X / REL_Y are touched, so scroll (already converted to wheel
 * events earlier in the chain) is unaffected. Fractions are carried per axis
 * so slow movement below 1 count is not lost.
 *
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT zmk_input_processor_pointer_accel

#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/input/input.h>
#include <drivers/input_processor.h>

/* A gap longer than this means a new movement started */
#define ACCEL_IDLE_US 100000
/* The other axis counts toward speed only if it moved this recently */
#define ACCEL_PAIR_US 20000

struct pointer_accel_config {
    int32_t min_factor;
    int32_t max_factor;
    int32_t speed_low;
    int32_t speed_high;
};

struct pointer_accel_data {
    uint32_t last_us[2];
    int32_t speed[2];   /* counts per second, smoothed */
    int32_t rem[2];     /* carried fraction, 1/1000 counts */
};

static uint32_t now_us(void) { return k_cyc_to_us_floor32(k_cycle_get_32()); }

static int32_t gain_for_speed(const struct pointer_accel_config *cfg, int32_t speed) {
    if (speed <= cfg->speed_low || cfg->speed_high <= cfg->speed_low) {
        return speed <= cfg->speed_low ? cfg->min_factor : cfg->max_factor;
    }
    if (speed >= cfg->speed_high) {
        return cfg->max_factor;
    }
    /* t in 0..1000, then smoothstep 3t^2 - 2t^3 */
    int64_t t = (int64_t)(speed - cfg->speed_low) * 1000 / (cfg->speed_high - cfg->speed_low);
    int64_t s = (3 * t * t * 1000 - 2 * t * t * t) / 1000000;
    return cfg->min_factor + (int32_t)((cfg->max_factor - cfg->min_factor) * s / 1000);
}

static int pointer_accel_handle_event(const struct device *dev, struct input_event *event,
                                      uint32_t param1, uint32_t param2,
                                      struct zmk_input_processor_state *state) {
    const struct pointer_accel_config *cfg = dev->config;
    struct pointer_accel_data *data = dev->data;

    if (event->type != INPUT_EV_REL ||
        (event->code != INPUT_REL_X && event->code != INPUT_REL_Y) || event->value == 0) {
        return ZMK_INPUT_PROC_CONTINUE;
    }

    int axis = event->code == INPUT_REL_X ? 0 : 1;
    int other = 1 - axis;
    uint32_t now = now_us();
    uint32_t dt = now - data->last_us[axis];
    int32_t mag = abs(event->value);

    if (data->last_us[axis] == 0 || dt > ACCEL_IDLE_US) {
        /* movement just started: treat as slow, forget old fraction */
        dt = ACCEL_IDLE_US;
        data->speed[axis] = 0;
        data->rem[axis] = 0;
    }
    if (dt < 1000) {
        dt = 1000; /* guard against bursts reported back to back */
    }

    int32_t inst = (int32_t)((int64_t)mag * 1000000 / dt);
    /* light smoothing so one noisy report does not jump the gain */
    data->speed[axis] = (data->speed[axis] + inst) / 2;
    data->last_us[axis] = now;

    int32_t sx = data->speed[axis];
    int32_t sy = (now - data->last_us[other] <= ACCEL_PAIR_US) ? data->speed[other] : 0;
    /* cheap hypot approximation: max + min/2 */
    int32_t speed = sx > sy ? sx + sy / 2 : sy + sx / 2;

    int32_t gain = gain_for_speed(cfg, speed);

    /* direction change: drop the carried fraction so reversals feel crisp */
    if ((data->rem[axis] > 0 && event->value < 0) || (data->rem[axis] < 0 && event->value > 0)) {
        data->rem[axis] = 0;
    }

    int32_t scaled = event->value * gain + data->rem[axis];
    int32_t out = scaled / 1000; /* truncates toward zero */
    data->rem[axis] = scaled - out * 1000;
    event->value = out;

    return ZMK_INPUT_PROC_CONTINUE;
}

static const struct zmk_input_processor_driver_api pointer_accel_driver_api = {
    .handle_event = pointer_accel_handle_event,
};

#define POINTER_ACCEL_INST(n)                                                                      \
    static struct pointer_accel_data pointer_accel_data_##n;                                       \
    static const struct pointer_accel_config pointer_accel_config_##n = {                          \
        .min_factor = DT_INST_PROP(n, min_factor),                                                 \
        .max_factor = DT_INST_PROP(n, max_factor),                                                 \
        .speed_low = DT_INST_PROP(n, speed_low),                                                   \
        .speed_high = DT_INST_PROP(n, speed_high),                                                 \
    };                                                                                             \
    DEVICE_DT_INST_DEFINE(n, NULL, NULL, &pointer_accel_data_##n, &pointer_accel_config_##n,       \
                          POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT,                        \
                          &pointer_accel_driver_api);

DT_INST_FOREACH_STATUS_OKAY(POINTER_ACCEL_INST)
