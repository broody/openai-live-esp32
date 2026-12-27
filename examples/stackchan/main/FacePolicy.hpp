// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "FaceAtlas.hpp"
#include <algorithm>
#include <cstdint>

namespace face {
// Called on the 20 ms stereo DMA block immediately after the hardware sends it.
// Subsample the duplicated L/R signal, keeping energy and a brightness proxy.
// Constant space, integer arithmetic only. A single word crosses into the UI.
inline __attribute__((always_inline)) uint32_t meter(const int16_t *pcm,
                                                     size_t frames,
                                                     uint8_t seq) {
  uint32_t volume = 0, edge = 0;
  if (frames > 480)
    frames = 480;
  for (size_t i = 0; i + 1 < frames; i += 4) {
    const int sample = pcm[i * 2], delta = sample - pcm[i * 2 + 2];
    volume += unsigned(sample < 0 ? -sample : sample);
    edge += unsigned(delta < 0 ? -delta : delta);
  }
  return (uint32_t(seq) << 24) | ((edge >> 11) << 12) | (volume >> 10);
}

struct Mouth {
  uint32_t word = 0, at = 0;
  int level = 0, roundness = 0;
  int update(uint32_t now_ms, uint32_t packet) {
    if (packet != word) {
      at = now_ms;
      word = packet;
    }
    const int strength = (now_ms - at < 60) ? int(word & 4095) : 0;
    const int edge = (word >> 12) & 4095;
    // Compress the wide range of voice levels. Values below the noise floor
    // and missing DMA events both ease the mouth back to the original smile.
    int goal = 0;
    if (strength > 7) {
      const int magnitude = strength - 7;
      goal = std::min(13, (16 * magnitude + 48) / (magnitude + 105));
      int target = std::clamp(340 - 2400 * edge / strength, 0, 256);
      roundness = (2 * roundness + target + 1) / 3;
    }
    const int desired = goal * 16;
    level += desired > level ? (3 * (desired - level) + 3) / 4
                             : -(level - desired + 1) / 2;
    if (level < 8) {
      level = 0;
      roundness = 0;
    }
    return lips((level + 8) / 16, (roundness + 64) / 128);
  }
};

// Rest at eye level. Allow only brief, shallow glances between blinks.
inline int eye_frame(uint32_t ms) {
  const uint32_t t = ms % 19700;
  constexpr uint32_t when[] = {3140, 7020, 10250, 14800, 16600};
  constexpr int next[] = {0, 1, 0, 2, 0};
  int dir = 0;
  for (int i = 0; i < 5; i++) {
    if (t < when[i])
      break;
    const auto n = t - when[i];
    if (n < 224) {
      constexpr int lids[] = {1, 2, 3, 4, 4, 3, 2, 1};
      return (n < 112 ? dir : next[i]) * 5 + lids[n / 28];
    }
    dir = n < 1040 ? next[i] : 0;
  }
  return dir * 5;
}
} // namespace face
