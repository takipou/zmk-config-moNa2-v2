/*
 * Scroll clamp input processor for moNa2.
 *
 * roBa (kumamuk pmw3610 driver) emitted at most one wheel notch per sensor
 * report and discarded the rest. moNa2 converts every 60 counts into a notch,
 * so a fast roll sends several notches in one report and the page jumps.
 * This processor limits REL_WHEEL / REL_HWHEEL to +-max-step per event.
 *
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT zmk_input_processor_scroll_clamp

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/input/input.h>
#include <drivers/input_processor.h>

struct scroll_clamp_config {
    int16_t max_step;
};

static int scroll_clamp_handle_event(const struct device *dev, struct input_event *event,
                                     uint32_t param1, uint32_t param2,
                                     struct zmk_input_processor_state *state) {
    const struct scroll_clamp_config *cfg = dev->config;

    if (event->type != INPUT_EV_REL ||
        (event->code != INPUT_REL_WHEEL && event->code != INPUT_REL_HWHEEL)) {
        return ZMK_INPUT_PROC_CONTINUE;
    }

    if (event->value > cfg->max_step) {
        event->value = cfg->max_step;
    } else if (event->value < -cfg->max_step) {
        event->value = -cfg->max_step;
    }

    return ZMK_INPUT_PROC_CONTINUE;
}

static const struct zmk_input_processor_driver_api scroll_clamp_driver_api = {
    .handle_event = scroll_clamp_handle_event,
};

#define SCROLL_CLAMP_INST(n)                                                                       \
    static const struct scroll_clamp_config scroll_clamp_config_##n = {                            \
        .max_step = DT_INST_PROP(n, max_step),                                                     \
    };                                                                                             \
    DEVICE_DT_INST_DEFINE(n, NULL, NULL, NULL, &scroll_clamp_config_##n, POST_KERNEL,              \
                          CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &scroll_clamp_driver_api);

DT_INST_FOREACH_STATUS_OKAY(SCROLL_CLAMP_INST)
