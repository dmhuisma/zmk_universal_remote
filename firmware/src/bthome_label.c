#include <stdio.h>

#include <zephyr/device.h>
#include <zephyr/devicetree.h>
#include <zephyr/logging/log.h>

#include <dt_lvgl.h>

#include "bthome_observer.h"

LOG_MODULE_REGISTER(bthome_label, CONFIG_ZMK_LOG_LEVEL);

// Shows observed BTHome values in dt-lvgl labels: each
// universal-remote,bthome-label node is a subscription
// (include/bthome_observer.h) that writes its value into its target label,
// formatted, or its stale-text while there is none.

#define DT_DRV_COMPAT universal_remote_bthome_label

struct bthome_label_config {
    const struct device *target;
    const char *format;
    const char *stale_text;
    uint8_t decimals;
};

static void set_text(const struct bthome_label_config *config, const char *text)
{
    int err = dt_lvgl_widget_set_text_async(config->target, text);
    if (err < 0) {
        LOG_WRN("Could not update %s: %d", config->target->name, err);
    }
}

static void label_update(const struct bthome_observer_sub *sub, const struct bthome_value *value)
{
    const struct bthome_label_config *config = sub->user_data;

    if (value == NULL) {
        set_text(config, config->stale_text);
        return;
    }

    char number[BTHOME_VALUE_MAX_BYTES + 24];
    int len = bthome_value_format(value, config->decimals, number, sizeof(number));
    if (len < 0) {
        LOG_WRN("Could not format the value for %s: %d", config->target->name, len);
        set_text(config, config->stale_text);
        return;
    }

    char text[CONFIG_DT_LVGL_ASYNC_UPDATE_TEXT_MAX_LEN + 1];
    snprintf(text, sizeof(text), config->format, number);
    set_text(config, text);
}

#define LABEL_DEFINE(inst)                                                                         \
    BUILD_ASSERT(DT_NODE_HAS_COMPAT(DT_INST_PHANDLE(inst, device),                                 \
                                    universal_remote_bthome_device),                               \
                 "A bthome-label's device must be a universal-remote,bthome-device");              \
    BUILD_ASSERT(BTHOME_OBJ_IS_KNOWN(DT_INST_PROP(inst, object_id)),                               \
                 "A bthome-label's object-id must be a known BTHome object ID");                   \
    BUILD_ASSERT(DT_INST_PROP(inst, decimals) <= 9, "A bthome-label shows at most 9 decimals");    \
                                                                                                   \
    static const struct bthome_label_config label_config_##inst = {                                \
        .target = DEVICE_DT_GET(DT_INST_PHANDLE(inst, target)),                                    \
        .format = DT_INST_PROP(inst, format),                                                      \
        .stale_text = DT_INST_PROP(inst, stale_text),                                              \
        .decimals = DT_INST_PROP(inst, decimals),                                                  \
    };                                                                                             \
                                                                                                   \
    BTHOME_OBSERVER_SUBSCRIBE(bthome_label_##inst,                                                 \
                              .device = BTHOME_OBSERVER_DEVICE(DT_INST_PHANDLE(inst, device)),     \
                              .object_id = DT_INST_PROP(inst, object_id),                          \
                              .index = DT_INST_PROP(inst, index), .callback = label_update,        \
                              .user_data = (void *)&label_config_##inst);

DT_INST_FOREACH_STATUS_OKAY(LABEL_DEFINE)
