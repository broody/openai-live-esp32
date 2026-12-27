// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "GuardianHooks.hpp"
#include "lvgl.h"
#include <cstdlib>

// Observe the same pointer samples as LVGL, including slow drags that never
// fire a velocity-based gesture. Page changes wait until the finger lifts.
class ScreenSwipe {
  lv_point_t origin{};
  bool down = false, excluded = false;
  bool face = true;

public:
  bool on_face() const { return face; }

  void watch(lv_indev_t *input) {
    lv_indev_add_event_cb(input, [](lv_event_t *event) {
      if (guardian::owns(lv_event_get_param(event)))
        static_cast<ScreenSwipe *>(lv_event_get_user_data(event))->excluded = true;
    }, LV_EVENT_PRESSED, this);
  }

  void sample(lv_indev_t *input, const lv_indev_data_t &data, bool covered) {
    const bool pressed = data.state == LV_INDEV_STATE_PRESSED;
    if (!down && !pressed) return;
    auto point = data.point;
    auto *display = lv_indev_get_display(input);
    if (lv_indev_get_ccw(input)) lv_display_rotate_point_ccw(display, &point);
    else lv_display_rotate_point(display, &point);
    if (!down) {
      origin = point;
      excluded = false;
    }
    down = pressed;
    excluded |= covered || guardian::reviewing();
    const int dx = std::abs(int(point.x - origin.x));
    const int dy = int(point.y - origin.y);
    // Cancel click dispatch on any drag, even one that reverses direction,
    // moves sideways, or starts on a provider, call or review button.
    if (dx >= 16 || std::abs(dy) >= 16) lv_indev_wait_release(input);
    if (pressed || excluded || std::abs(dy) < 44 || 4 * std::abs(dy) < 5 * dx) return;
    face = dy > 0;
  }
};
