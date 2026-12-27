// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "live_esp32.h"
#include "lvgl.h"

namespace face {
// Installation and visibility are called with the BSP display lock held.
void init(lv_obj_t *screen, lv_obj_t *button, lv_indev_t *touch);
bool update(const live_esp32_status_t &state, bool wifi, bool covered);
void diagnostics();
} // namespace face
