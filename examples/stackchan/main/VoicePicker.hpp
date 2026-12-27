// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "lvgl.h"

// The first 54 pixels of the idle controls screen are reserved for these
// buttons. Both are hidden while the full-height captions are in use.
class VoicePicker {
  using Select = bool (*)(bool);
  Select select{};
  lv_obj_t *bar{}, *choices[2]{}, *labels[2]{};
  bool missing = false;
  int shown = -1;

  void render(bool alt) {
    if (shown == int(alt)) return;
    shown = int(alt);
    for (int i = 0; i < 2; ++i) {
      const bool current = shown == i;
      const uint32_t accent = i == 0 ? 0x48467b : missing ? 0x714216 : 0x126258;
      lv_obj_set_style_bg_color(choices[i], lv_color_hex(current ? accent : 0x202831), 0);
      lv_obj_set_style_text_color(labels[i], lv_color_hex(current ? 0xffffff : 0xc3cdd8), 0);
      const char *name = i == 0 ? "OpenAI  $" : missing ? "XiaoZhi\nSetup needed" : "XiaoZhi";
      lv_label_set_text_fmt(labels[i], "%s%s", current ? LV_SYMBOL_OK "  " : "", name);
      lv_obj_center(labels[i]);
    }
  }

public:
  void init(Select callback, bool setup_needed = false) {
    missing = setup_needed;
    select = callback;
    bar = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(bar);
    lv_obj_set_pos(bar, 10, 6);
    lv_obj_set_size(bar, 300, 44);
    lv_obj_set_scrollable(bar, false);
    lv_obj_set_hidden(bar, true);
    for (int i = 0; i < 2; ++i) {
      auto *button = choices[i] = lv_obj_create(bar);
      lv_obj_remove_style_all(button);
      lv_obj_set_size(button, 146, 44);
      lv_obj_set_pos(button, i == 1 ? 0 : 154, 0);
      lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
      lv_obj_set_style_radius(button, 10, 0);
      lv_obj_set_scrollable(button, false);
      lv_obj_set_clickable(button, true);
      lv_obj_set_press_lock(button, false);
      auto *label = labels[i] = lv_label_create(button);
      lv_obj_set_clickable(label, false);
      lv_obj_set_style_text_font(label, &lv_font_montserrat_14, 0);
      lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
      lv_obj_add_event_cb(button, [](lv_event_t *event) {
        auto *p = static_cast<VoicePicker *>(lv_event_get_user_data(event));
        if (lv_obj_is_hidden(p->bar)) return;
        const bool alt = lv_event_get_target_obj(event) == p->choices[1];
        // The controller rechecks the start gate even if Start raced this tap.
        if (p->select(alt)) p->render(alt);
      }, LV_EVENT_CLICKED, this);
    }
  }
  void draw(bool controls, bool busy, bool alt) {
    if (!bar) return;
    lv_obj_set_hidden(bar, !controls || busy);
    if (controls && !busy) render(alt);
  }
  bool visible() const { return bar && !lv_obj_is_hidden(bar); }
};
