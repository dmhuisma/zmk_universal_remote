#pragma once

#include <stdbool.h>

// src/motion_pointer.c moves the host's pointer as the remote turns, while the
// Touchpad screen is shown and its Motion toggle is on. src/touchpad.c drives
// it with these; both are safe to call from any thread.

// The Touchpad screen was shown, or left.
void motion_pointer_set_shown(bool shown);

// A finger is on the pad, or has just lifted. The pointer ignores the remote
// turning until shortly after, so tapping the pad does not jolt it.
void motion_pointer_set_touching(bool touching);

// Light sleep (src/light_sleep.c), which needs the MPU6050 to itself. Suspend
// stops the gyroscope and returns once nothing here touches the MPU6050; not
// from the system work queue. With Tilt on, it first measures and saves the
// gyroscope's offset if the remote lies still, which takes about half a
// second. Resume, once the I2C bus works again, starts the
// gyroscope again if it is wanted, or parks the MPU6050.
void motion_pointer_suspend(void);
void motion_pointer_resume(void);
