// SPDX-License-Identifier: Apache-2.0
#include "Face.hpp"
#include "GuardianHooks.hpp"
#include "VoicePicker.hpp"
#include "ScreenSwipe.hpp"
#include "FacePolicy.hpp"
#include "FaceSignal.hpp"
#include "bsp/m5stack_core_s3.h"
#include "esp_log.h"
#include "esp_timer.h"

extern "C" const uint8_t _binary_robot_face_bin_start[];
extern "C" const uint8_t _binary_robot_face_bin_end[];

namespace face {
namespace {
// Immutable, flash-backed tiles. LVGL only flushes the parts that changed.
struct Sprite {
  lv_obj_t *image{};
  lv_image_dsc_t *frames{};
  int index = -1;
  void set(int i) {
    if (index == i)
      return;
    index = i;
    lv_image_set_src(image, frames + i);
  }
  template <size_t N>
  void init(lv_obj_t *parent, const Tiles &tile, lv_image_dsc_t (&storage)[N]) {
    assert(int(N) == tile.count);
    frames = storage;
    for (size_t i = 0; i < N; i++) {
      auto &d = frames[i];
      d.header.magic = LV_IMAGE_HEADER_MAGIC;
      d.header.cf = LV_COLOR_FORMAT_RGB565;
      d.header.w = tile.w;
      d.header.h = tile.h;
      d.header.stride = tile.w * 2;
      d.data_size = tile.bytes();
      d.data = _binary_robot_face_bin_start + tile.at(i);
    }
    image = lv_image_create(parent);
    lv_obj_set_clickable(image, false);
    lv_obj_set_pos(image, tile.x, tile.y);
    set(0);
  }
};
lv_obj_t *panel = nullptr;
Sprite backdrop, look, smile, light;
lv_image_dsc_t still[1]{}, glances[eyes.count]{}, poses[mouth.count]{},
    signals[icon.count]{};
Mouth speech;
VoicePicker picker;
ScreenSwipe navigation;
lv_indev_read_cb_t read_touch;
bool blocked = false;
uint32_t changes = 0, blinks = 0;
void tick(lv_timer_t *) {
  if (!navigation.on_face() || blocked)
    return;
  const auto now = uint32_t(esp_timer_get_time() / 1000);
  const int e = eye_frame(now);
  if (e % 5 == 4 && look.index % 5 != 4)
    ++blinks;
  look.set(e);
  const int m = speech.update(now, board::speaker_level());
  if (smile.index != m)
    ++changes;
  smile.set(m);
}
void read_and_navigate(lv_indev_t *input, lv_indev_data_t *data) {
  read_touch(input, data);
  navigation.sample(input, *data, blocked);
}
} // namespace

void init(lv_obj_t *screen, lv_obj_t *button, lv_indev_t *touch) {
  assert(size_t(_binary_robot_face_bin_end - _binary_robot_face_bin_start) ==
         icon.end());
  if (live_esp32_dual()) picker.init(live_esp32_select_alternate, live_esp32_needs_setup());
  guardian::init_view();
  (void)button;
  panel = lv_obj_create(screen);
  lv_obj_remove_style_all(panel);
  lv_obj_set_pos(panel, 0, 0);
  lv_obj_set_size(panel, 320, 240);
  lv_obj_set_scrollable(panel, false);
  lv_obj_set_clickable(panel, true);
  lv_obj_set_style_bg_color(panel, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
  backdrop.init(panel, base, still);
  look.init(panel, eyes, glances);
  smile.init(panel, mouth, poses);
  light.init(panel, icon, signals);
  if (touch && (read_touch = lv_indev_get_read_cb(touch))) {
    navigation.watch(touch);
    lv_indev_set_read_cb(touch, read_and_navigate);
  }
  lv_timer_create(tick, 30, nullptr);
  ESP_LOGI("Face", "Animated face ready, swipe up for controls, down for face");
}
bool update(const live_esp32_status_t &s, bool wifi, bool covered) {
  guardian::draw();
  blocked = covered;
  const bool visible = navigation.on_face() && !blocked;
  picker.draw(!navigation.on_face() && !covered && !guardian::reviewing(),
              s.busy, live_esp32_alternate());
  lv_obj_set_hidden(panel, !visible);
  if (visible) {
    light.set(!wifi                        ? Offline
              : s.photo_busy               ? Camera
              : s.muted && s.busy          ? Muted
              : s.standby                  ? Standby
              : s.active                   ? Mic
              : s.busy || (!s.instant_ready && !live_esp32_dual()) ? Connecting
                                           : None);
  }
  return visible;
}
void diagnostics() {
  if (!bsp_display_lock(100))
    return;
  ESP_LOGI("Face", "visible=%d eye=%d mouth=%d icon=%d changes=%lu blinks=%lu picker=%d",
           int(navigation.on_face() && !blocked), look.index, smile.index, light.index,
           (unsigned long)changes, (unsigned long)blinks, picker.visible());
  bsp_display_unlock();
}
} // namespace face
