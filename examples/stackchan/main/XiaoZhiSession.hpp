// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "XiaoZhiProtocol.hpp"

namespace xiaozhi {
// 24 kHz I2S to 16 kHz mono. Two mirrored phases of a 24-tap Hamming
// windowed sinc, cutoff 7080 Hz. Sum of absolute Q15 weights is 53437,
// so even full-scale 16-bit input fits the signed 32-bit accumulator.
class Microphone {
  int16_t block[22 + 480]{};
  int chunks = 0;
  unsigned drain = 0;
  uint32_t epoch = 0;
public:
  int16_t pcm[960]{};
  void discard(unsigned blocks) {
    chunks = 0;
    drain = blocks;
    memset(block, 0, sizeof(block));
  }
  int16_t *input() { return block + 22; }
  bool push(uint32_t before, uint32_t after) {
    // Drop partial frames, filter history and the six-block RX DMA backlog.
    if (before != after || (after & 1u) || epoch != after) {
      epoch = after;
      discard(7);
      return false;
    }
    if (drain) { --drain; return false; }
    constexpr int16_t taps[] = {
        67, 15, -164, 115, 361, -619, -342, 1701, -662, -3558, 5888, 18549,
        13608, -584, -3149, 1385, 885, -977, -38, 430, -132, -110, 83, 15};
    auto *dest = pcm + chunks * 320;
    for (int i = 0; i < 480; i += 3) {
      int32_t a = 0, b = 0;
      for (int j = 0; j < 24; ++j) {
        a += block[i + j] * taps[j];
        b += block[i + 24 - j] * taps[j];
      }
      *dest++ = int16_t(std::clamp<int32_t>(a / 32768, -32768, 32767));
      *dest++ = int16_t(std::clamp<int32_t>(b / 32768, -32768, 32767));
    }
    memcpy(block, block + 480, 22 * sizeof(int16_t));
    if (++chunks != 3) return false;
    chunks = 0;
    return true;
  }
};

// Called only by the Live controller after an explicit start. The transport
// and audio objects are scoped to one call and close on every return path.
template<class Socket, class Media, class Control>
const char *conversation(unsigned version, Socket &ws, Media &media, const Control &control) {
  Protocol protocol(version);
  Microphone mic;
  Frame frame;
  uint8_t packet[16 + max_audio]{};
  const int h = prefix(version);
  if (control.cancelled() || !protocol.hello(ws)) return "XiaoZhi unavailable";
  uint32_t last = ws.now();
  while (!control.cancelled()) {
    const bool listening = protocol.ready() && !protocol.speaking;
    ws.read(frame, listening ? 0 : 20);
    if (control.cancelled() || frame.kind == Frame::Closed) return "XiaoZhi disconnected";
    if (ws.now() - last >= (protocol.ready() ? 90000u : 10000u)) return "XiaoZhi timed out";
    if (frame.kind == Frame::Text) {
      const auto event = protocol.receive(frame, control.caption);
      if (event == Event::Invalid) return "XiaoZhi protocol error";
      if (event == Event::End) return "XiaoZhi ended";
      if (event == Event::Ready || event == Event::Resume) {
        if (event == Event::Ready && !media.open()) return "XiaoZhi audio unavailable";
        if (control.cancelled() || !protocol.listen(ws)) return "XiaoZhi disconnected";
        if (event == Event::Ready) control.ready();
        // Drain output DMA and stale microphone samples after a reply.
        mic.discard(event == Event::Resume ? 14 : 7);
      }
      if (event != Event::Ignore) last = ws.now();
    } else if (frame.kind == Frame::Audio) {
      if (!protocol.speaking || !valid_audio(frame.data, version, frame.size) ||
          !media.play(frame.data + h, frame.size - h)) return "XiaoZhi invalid audio";
      control.traffic(false, 0);
      last = ws.now();
    }
    if (!protocol.ready() || protocol.speaking) continue;
    const auto epoch = control.mic_state();
    if (control.cancelled() || !media.capture(mic.input())) return "XiaoZhi microphone stopped";
    if (!mic.push(epoch, control.mic_state())) continue;
    unsigned peak = 0;
    for (auto sample : mic.pcm)
      peak = std::max(peak, unsigned(sample < 0 ? -int(sample) : sample));
    const int size = media.encode(mic.pcm, packet + h, max_audio);
    if (size <= 0 || size > max_audio) return "XiaoZhi encode error";
    pack(packet, version, size, ws.now());
    if (control.cancelled()) break;
    if (epoch != control.mic_state()) { mic.discard(7); continue; }
    if (!ws.audio(packet, h + size)) return "XiaoZhi upload failed";
    control.traffic(true, peak);
  }
  return "XiaoZhi disconnected";
}
} // namespace xiaozhi
