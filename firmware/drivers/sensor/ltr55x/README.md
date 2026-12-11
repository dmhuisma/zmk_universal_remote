# Lite-On LTR-329 driver (vendored)

A copy of Zephyr's `drivers/sensor/liteon/ltr55x` and
`dts/bindings/sensor/liteon,ltr329.yaml` from upstream commit
[`43d6f06`](https://github.com/zephyrproject-rtos/zephyr/tree/43d6f06f1e20b957afed991202616dcf398536b7/drivers/sensor/liteon/ltr55x).
ZMK's Zephyr (4.1) predates the driver.

It drives the remote's LTR-303ALS-01 (U8): the LTR-303 is an LTR-329 with an
interrupt pin, with the same registers and the same PART_ID (0xA0) and
MANUFAC_ID (0x05). The interrupt is unused, so the remote uses the
`liteon,ltr329` compatible.

Changes from upstream:

- `LOG_ERR_DEVICE_NOT_READY()`, which Zephyr 4.1 lacks, is a plain `LOG_ERR()`.
- Both channels reading zero is reported as 0 lux. Upstream returns
  `-EINVAL` and logs a warning, so every reading in a dark room failed.
- The Kconfig drops `DT_HAS_LITEON_LTR553_ENABLED`, whose binding isn't
  copied.
- Device power management: `PM_DEVICE_ACTION_TURN_ON` sets the sensor up
  again after its power was cut, for the remote's light sleep
  (src/light_sleep.c). Upstream has no power management, so moving to it
  needs this added there, as a patch in patches/zephyr/.

**When ZMK moves to a Zephyr that has this driver, delete this folder and
`dts/bindings/sensor/liteon,ltr329.yaml`.** Until then the duplicate binding
and driver will fail the build, which is the reminder.
