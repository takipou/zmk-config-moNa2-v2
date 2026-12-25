/*
 * Scroll clamp input processor for moNa2.
 *
 * 1) Limits REL_WHEEL / REL_HWHEEL to +-max-step per event.
 * 3) If notch-threshold > 0, the same whole-notch mode is used all the time
 *    (roBa-like: one full notch per notch-threshold of travel). Apps such as
 *    Acrobat / DocuWorks treat every sub-notch event as a full step.
 * 2) While Ctrl is held (ctrl-notch > 0), accumulates wheel values and emits
 *    only whole notches. With smooth scrolling every event is a 1/16 notch, and
 *    apps such as Acrobat zoom one full step per Ctrl+wheel event, so the zoom
 *    jumps wildly. Sending whole notches makes Ctrl+wheel zoom behave like a
 *    normal mouse.
 *
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT zmk_input_processor_scroll_clamp

#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/input/input.h>
#include <drivers/input_processor.h>
#include <zmk/hid.h>
#include <dt-bindings/zmk/modifiers.h>

struct scroll_clamp_config {
    int16_t max_step;
    int16_t ctrl_notch;
    int16_t ctrl_threshold;
    int16_t notch_threshold;
    int16_t first_threshold;
};

struct scroll_clamp_data {
    int32_t acc[2]; /* 0: WHEEL, 1: HWHEEL */
    int64_t last_emit_ms[2]; /* when the last notch was sent */
    bool primed[2];          /* head start already given for this gesture */
};

/* A pause longer than this starts a new scroll gesture */
#define SCROLL_IDLE_MS 300

static bool ctrl_held(void) {
    return (zmk_hid_get_explicit_mods() & (MOD_LCTL | MOD_RCTL)) != 0;
}

static int scroll_clamp_handle_event(const struct device *dev, struct input_event *event,
                                     uint32_t param1, uint32_t param2,
                                     struct zmk_input_processor_state *state) {
    const struct scroll_clamp_config *cfg = dev->config;
    struct scroll_clamp_data *data = dev->data;

    if (event->type != INPUT_EV_REL ||
        (event->code != INPUT_REL_WHEEL && event->code != INPUT_REL_HWHEEL)) {
        return ZMK_INPUT_PROC_CONTINUE;
    }

    if (event->value == 0) {
        /* nothing to scroll; do not let it count as a new gesture or a direction */
        return ZMK_INPUT_PROC_CONTINUE;
    }

    int axis = event->code == INPUT_REL_WHEEL ? 0 : 1;

    int32_t threshold = 0;
    if (cfg->ctrl_notch > 0 && ctrl_held()) {
        threshold = cfg->ctrl_threshold > 0 ? cfg->ctrl_threshold : cfg->ctrl_notch;
    } else if (cfg->ctrl_notch > 0 && cfg->notch_threshold > 0) {
        /* roBa-like notch mode: always send whole notches only */
        threshold = cfg->notch_threshold;
    }

    if (threshold > 0) {
        int64_t now = k_uptime_get();

        /* direction change: start over so a reversal reacts immediately */
        if ((data->acc[axis] > 0 && event->value < 0) ||
            (data->acc[axis] < 0 && event->value > 0)) {
            data->acc[axis] = 0;
            data->primed[axis] = false;
        }

        /* No notch for a while = a new scroll gesture. Give a one-time head start so
           the first notch needs only first-threshold of travel. Judged by the last
           notch sent (not the last sensor event), so resting-hand jitter cannot hide it. */
        bool idle = (now - data->last_emit_ms[axis]) > SCROLL_IDLE_MS;
        if (idle && !data->primed[axis] && cfg->first_threshold > 0 &&
            cfg->first_threshold < threshold) {
            int32_t head = threshold - cfg->first_threshold;
            data->acc[axis] = event->value > 0 ? head : -head;
            data->primed[axis] = true;
        }

        data->acc[axis] += event->value;

        if (data->acc[axis] >= threshold || data->acc[axis] <= -threshold) {
            event->value = data->acc[axis] > 0 ? cfg->ctrl_notch : -cfg->ctrl_notch;
            data->acc[axis] = 0; /* roBa: the rest is discarded after each notch */
            data->last_emit_ms[axis] = now;
            data->primed[axis] = false;
        } else {
            event->value = 0;
        }
        /* never queue up more than one extra notch */
        if (abs(data->acc[axis]) > threshold) {
            data->acc[axis] = data->acc[axis] > 0 ? threshold : -threshold;
        }
        return ZMK_INPUT_PROC_CONTINUE;
    }

    data->acc[0] = 0;
    data->acc[1] = 0;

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
    static struct scroll_clamp_data scroll_clamp_data_##n;                                         \
    static const struct scroll_clamp_config scroll_clamp_config_##n = {                            \
        .max_step = DT_INST_PROP(n, max_step),                                                     \
        .ctrl_notch = DT_INST_PROP(n, ctrl_notch),                                                 \
        .ctrl_threshold = DT_INST_PROP(n, ctrl_threshold),                                         \
        .notch_threshold = DT_INST_PROP(n, notch_threshold),                                       \
        .first_threshold = DT_INST_PROP(n, first_threshold),                                       \
    };                                                                                             \
    DEVICE_DT_INST_DEFINE(n, NULL, NULL, &scroll_clamp_data_##n, &scroll_clamp_config_##n,         \
                          POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT,                        \
                          &scroll_clamp_driver_api);

DT_INST_FOREACH_STATUS_OKAY(SCROLL_CLAMP_INST)
