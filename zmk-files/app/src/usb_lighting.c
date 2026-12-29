/*
 * Lighting control from the computer over USB.
 *
 * A second HID interface, separate from the keyboard one, with a single 8-byte feature report on
 * vendor usage page 0xFF47, usage 1:
 *   0: 'G'   1: version (1)   2: 1 = on, 0 = off   3: mood (0 = keep)   4: brightness 1-100 (0 = keep)
 *   5-7: reserved, 0
 * Writing it applies the settings to both halves. Reading it returns the current ones.
 * Brightness scales the keyboard's own brightness setting; it never exceeds it. Nothing is saved to
 * flash, and an idle keyboard stays dark until it is used again.
 *
 * SPDX-License-Identifier: MIT
 */

#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/kernel.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/usb/class/usb_hid.h>
#include <zephyr/logging/log.h>

#include <drivers/behavior.h>
#include <dt-bindings/zmk/rgb.h>
#include <zmk/behavior.h>
#include <zmk/events/position_state_changed.h>
#include <zmk/rgb_underglow.h>
#if IS_ENABLED(CONFIG_ZMK_SPLIT)
#include <zmk/split/central.h>
#endif

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#define REPORT_LEN 8
#define REPORT_MAGIC 'G'
#define REPORT_VERSION 1
#define FEATURE_REPORT 0x300
#define RESYNC_INTERVAL K_SECONDS(30)
#define CONNECT_RESYNCS 5
#define CONNECT_RESYNC_INTERVAL K_MSEC(700)

static const uint8_t report_desc[] = {
    0x06, 0x47, 0xFF, // Usage Page (Vendor 0xFF47)
    0x09, 0x01,       // Usage (1)
    0xA1, 0x01,       // Collection (Application)
    0x15, 0x00,       //   Logical Minimum (0)
    0x26, 0xFF, 0x00, //   Logical Maximum (255)
    0x75, 0x08,       //   Report Size (8)
    0x95, REPORT_LEN, //   Report Count
    0x09, 0x02,       //   Usage (2)
    0xB1, 0x02,       //   Feature (Data, Variable, Absolute)
    0xC0,             // End Collection
};

static atomic_t pending;
#if IS_ENABLED(CONFIG_ZMK_SPLIT)
static atomic_t controlled;   // the computer has sent something since power-on
static atomic_t quick_resyncs; // still to send after the other half connected
#endif

static struct zmk_behavior_binding host_binding(uint32_t settings) {
    return (struct zmk_behavior_binding){
        .behavior_dev = DEVICE_DT_NAME(DT_NODELABEL(rgb_ug)),
        .param1 = RGB_HOST_CMD,
        .param2 = settings,
    };
}

#if IS_ENABLED(CONFIG_ZMK_SPLIT)
// The other half may have been off or out of reach when a command came. It ignores repeats.
static void resync_handler(struct k_work *work) {
    struct zmk_behavior_binding binding = host_binding(zmk_rgb_underglow_get_host());
    struct zmk_behavior_binding_event event = {.timestamp = k_uptime_get()};
    for (int i = 0; i < ZMK_SPLIT_CENTRAL_PERIPHERAL_COUNT; i++) {
        zmk_split_central_invoke_behavior(i, &binding, event, true);
    }
    bool quick = atomic_get(&quick_resyncs) > 0;
    if (quick) {
        atomic_dec(&quick_resyncs);
    }
    k_work_schedule(k_work_delayable_from_work(work),
                    quick ? CONNECT_RESYNC_INTERVAL : RESYNC_INTERVAL);
}
static K_WORK_DELAYABLE_DEFINE(resync_work, resync_handler);

// Several times, because the link drops commands until it is encrypted
void zmk_usb_lighting_peripheral_ready(void) {
    if (atomic_get(&controlled)) {
        atomic_set(&quick_resyncs, CONNECT_RESYNCS);
        k_work_reschedule(&resync_work, K_MSEC(200));
    }
}
#endif

static void apply_handler(struct k_work *work) {
    struct zmk_behavior_binding binding = host_binding((uint32_t)atomic_get(&pending));
    struct zmk_behavior_binding_event event = {
        .timestamp = k_uptime_get(),
#if IS_ENABLED(CONFIG_ZMK_SPLIT)
        .source = ZMK_POSITION_STATE_CHANGE_SOURCE_LOCAL,
#endif
    };
    zmk_behavior_invoke_binding(&binding, event, true);
#if IS_ENABLED(CONFIG_ZMK_SPLIT)
    atomic_set(&controlled, 1);
    k_work_reschedule(&resync_work, atomic_get(&quick_resyncs) > 0 ? CONNECT_RESYNC_INTERVAL
                                                                   : RESYNC_INTERVAL);
#endif
}
static K_WORK_DEFINE(apply_work, apply_handler);

static int set_report(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                      uint8_t **data) {
    const uint8_t *r = *data;
    if ((setup->wValue & 0xFF00) != FEATURE_REPORT || *len != REPORT_LEN || r[0] != REPORT_MAGIC ||
        r[1] != REPORT_VERSION || r[2] > 1 || r[3] > zmk_rgb_underglow_effect_max() || r[4] > 100) {
        return -EINVAL;
    }
    atomic_set(&pending, RGB_HOST_VAL(r[2], r[3], r[4]));
    k_work_submit(&apply_work);
    return 0;
}

static int get_report(const struct device *dev, struct usb_setup_packet *setup, int32_t *len,
                      uint8_t **data) {
    static uint8_t reply[REPORT_LEN];
    if ((setup->wValue & 0xFF00) != FEATURE_REPORT) {
        return -ENOTSUP;
    }
    uint32_t now = zmk_rgb_underglow_get_host();
    reply[0] = REPORT_MAGIC;
    reply[1] = REPORT_VERSION;
    reply[2] = RGB_HOST_ON(now);
    reply[3] = RGB_HOST_EFFECT(now);
    reply[4] = RGB_HOST_BRIGHTNESS(now);
    *data = reply;
    *len = MIN(setup->wLength, REPORT_LEN);
    return 0;
}

static const struct hid_ops ops = {.get_report = get_report, .set_report = set_report};

static int usb_lighting_init(void) {
    const struct device *dev = device_get_binding("HID_1");
    if (dev == NULL) {
        LOG_ERR("No second HID device");
        return -ENODEV;
    }
    usb_hid_register_device(dev, report_desc, sizeof(report_desc), &ops);
    return usb_hid_init(dev);
}

// Must be registered before USB is enabled
BUILD_ASSERT(CONFIG_ZMK_USB_INIT_PRIORITY > 93);
SYS_INIT(usb_lighting_init, APPLICATION, 93);
