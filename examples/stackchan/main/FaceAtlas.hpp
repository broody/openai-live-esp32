// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstddef>
namespace face {
struct Tiles {
  int x, y, w, h, count;
  size_t offset;
  constexpr size_t bytes() const { return size_t(w) * h * 2; }
  constexpr size_t at(int n) const { return offset + n * bytes(); }
  constexpr size_t end() const { return at(count); }
};
constexpr int openings = 13, shapes = 3;
constexpr Tiles base{0, 0, 320, 240, 1, 0};
constexpr Tiles eyes{40, 12, 240, 152, 15, base.end()};
constexpr Tiles mouth{108, 164, 104, 68, 1 + shapes * openings, eyes.end()};
enum Indicator { None, Connecting, Standby, Camera, Muted, Mic, Offline };
constexpr Tiles icon{288, 4, 28, 24, 7, mouth.end()};
constexpr int lips(int level, int shape) {
  return level == 0 ? 0 : shape * openings + level;
}
} // namespace face
