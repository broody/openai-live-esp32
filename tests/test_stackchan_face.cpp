// SPDX-License-Identifier: Apache-2.0
#include "../examples/stackchan/main/FacePolicy.hpp"
#include <cassert>
#include <cstdio>
#include <random>
using namespace face;
int main() {
  int16_t speakers[2 * 480]{};
  Mouth m{};
  auto simulate = [&](int strength, int edge, int frame) {
    for (int i = 0; i < 480; i++) {
      int value = (i % 2 ? strength - edge : strength) * (i % 8 >= 4 ? -1 : 1);
      speakers[2 * i] = speakers[2 * i + 1] = value;
    }
    return m.update(uint32_t(frame * 30), meter(speakers, 480, uint8_t(frame)));
  };
  assert(simulate(0, 0, 1) == 0 && simulate(25, 1, 2) == 0);
  for (int n = 3; n < 9; n++)
    simulate(300, 120, n);
  int soft = m.level;
  assert(soft > 0);
  for (int n = 9; n < 20; n++)
    simulate(4200, 1600, n);
  assert(m.level > soft && m.roundness < 64);
  for (int n = 20; n < 30; n++)
    simulate(4200, 130, n);
  assert(m.roundness >= 192);
  for (int n = 30; n < 36; n++)
    simulate(0, 0, n);
  assert(m.level == 0);
  assert(simulate(25000, 1100, 36) > 0);
  const uint32_t last = m.word;
  for (int n = 37; n <= 44; n++)
    m.update(n * 30, last);
  assert(m.level == 0); // stopped channel, no further interrupts
  std::mt19937 engine{27};
  for (unsigned n = 0; n < 20000; n++) {
    for (auto &sample : speakers)
      sample = static_cast<int16_t>(engine());
    auto word = meter(speakers, 480, uint8_t(n));
    assert((word >> 24) == uint8_t(n));
    int cell = m.update(uint32_t(0xfffff000u + n * 30), word);
    assert(cell >= 0 && cell < mouth.count);
    assert(eye_frame(n) >= 0 && eye_frame(n) < eyes.count);
  }
  assert(eye_frame(0) == 0 && eye_frame(3250) == 4);
  assert(eye_frame(7600) == 5 && eye_frame(8400) == 0);
  assert(eye_frame(15300) == 10 && eye_frame(15900) == 0);
  assert(icon.end() < 2 * 1024 * 1024);
  puts("Passed silence, level, timbre, pause, interrupted playback, wraparound "
       "and atlas bounds.");
}
