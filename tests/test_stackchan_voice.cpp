// SPDX-License-Identifier: Apache-2.0
// In-memory XiaoZhi service. No network, hardware or credentials.
// Exercise the same session loop and resampler as the firmware, using the
// desktop Opus ABI for actual 16 kHz encode and 24 kHz decode.
#include "VoiceRoute.hpp"
#include "XiaoZhiSession.hpp"
#include "XiaoZhiProfile.hpp"
#include <cassert>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

extern "C" {
struct OpusEncoder;
struct OpusDecoder;
OpusEncoder *opus_encoder_create(int, int, int, int *);
OpusDecoder *opus_decoder_create(int, int, int *);
void opus_encoder_destroy(OpusEncoder *);
void opus_decoder_destroy(OpusDecoder *);
int opus_encode(OpusEncoder *, const int16_t *, int, uint8_t *, int);
int opus_decode(OpusDecoder *, const uint8_t *, int, int16_t *, int, int);
}

namespace {
using namespace xiaozhi;
using namespace std::string_literals;
constexpr char welcome[] =
    R"({"type":"hello","transport":"websocket","session_id":"local-01",)"
    R"("audio_params":{"format":"opus","sample_rate":24000,"channels":1,"frame_duration":60}})";
constexpr char listen[] =
    R"({"session_id":"local-01","type":"listen","state":"start","mode":"auto"})";

struct Simulation {
  OpusEncoder *encoder{};
  OpusDecoder *decoder{};
  unsigned version = 1, ticks = 0, reads = 0, uploads = 0, replies = 0;
  unsigned elapsed = 0, epoch = 0, captions = 0, ready_calls = 0;
  bool stopped = false, fail_write = false, fail_audio = false;
  std::vector<std::string> sent;
  std::vector<uint8_t> last;
  std::function<void(Frame &)> inbound;
  std::function<void()> during_encode;
  std::function<void(bool, const char *)> caption = [&](bool user, const char *line) {
    assert(!strcmp(line, user ? "hello" : "reply"));
    ++captions;
  };
  ~Simulation() {
    if (encoder) opus_encoder_destroy(encoder);
    if (decoder) opus_decoder_destroy(decoder);
  }
  bool open() {
    assert(!encoder && !decoder);
    if (fail_audio) return false;
    int err;
    encoder = opus_encoder_create(16000, 1, 2048, &err);
    assert(!err && encoder);
    decoder = opus_decoder_create(24000, 1, &err);
    assert(!err && decoder);
    return true;
  }
  bool cancelled() const { return stopped; }
  uint32_t mic_state() const { return epoch; }
  std::function<void()> ready = [&] { ++ready_calls; };
  void traffic(bool upload, unsigned peak) const {
    assert(upload ? peak > 500 : !peak);
  }
  unsigned now() const { return elapsed; }
  void read(Frame &f, int wait) {
    ++ticks;
    assert(ticks < 6000);
    elapsed += wait;
    f.kind = Frame::None;
    if (inbound) inbound(f);
  }
  static void deliver(Frame &f, std::string s) {
    f.size = int(s.size());
    f.kind = Frame::Text;
    if (f.size <= max_message) memcpy(f.data, s.data(), f.size);
  }
  bool text(char *s) {
    sent.emplace_back(s);
    return !fail_write;
  }
  bool capture(int16_t *pcm) {
    assert(ready_calls == 1);
    ++reads;
    elapsed += 20;
    for (int i = 0; i < 480; ++i) pcm[i] = int16_t(6000 * sin(i * 0.261799388));
    return true;
  }
  int encode(int16_t *pcm, uint8_t *p, int capacity) {
    if (during_encode) during_encode();
    return opus_encode(encoder, pcm, 960, p, capacity);
  }
  bool audio(uint8_t *p, int n) {
    assert(!stopped && !(epoch & 1u) && valid_audio(p, version, n));
    ++uploads;
    last.assign(p, p + n);
    return true;
  }
  bool play(uint8_t *p, int n) {
    int16_t pcm[1440];
    assert(opus_decode(decoder, p, n, pcm, 1440, 0) == 1440);
    assert(*std::max_element(pcm, pcm + 1440) > 500);
    ++replies;
    elapsed += 60;
    return true;
  }
  std::string run() { return conversation(version, *this, *this, *this); }
};

void round_trip(unsigned v) {
  Simulation s;
  s.version = v;
  unsigned step = 0;
  s.inbound = [&](Frame &f) {
    if (s.ticks == 1) return Simulation::deliver(f, welcome);
    if (!s.uploads) return;
    if (s.uploads == 2) return Simulation::deliver(f, R"({"type":"goodbye"})");
    switch (++step) {
    case 1: return Simulation::deliver(f, R"({"type":"stt","text":"hello"})");
    case 2: return Simulation::deliver(f, R"({"type":"tts","state":"start"})");
    case 3: return Simulation::deliver(f, R"({"type":"tts","state":"sentence_start","text":"reply"})");
    case 4:
      f.kind = Frame::Audio;
      f.size = int(s.last.size());
      memcpy(f.data, s.last.data(), s.last.size());
      return;
    case 5: return Simulation::deliver(f, R"({"type":"mcp","payload":{"method":"guardian_review"}})");
    case 6: return Simulation::deliver(f, R"({"type":"system","command":"reboot"})");
    case 7:
      assert(s.reads == 11);
      return Simulation::deliver(f, R"({"type":"tts","state":"stop"})");
    }
  };
  assert(s.run() == "XiaoZhi ended");
  assert(s.sent.size() == 3 && s.sent[1] == listen && s.sent[2] == listen);
  assert(s.sent[0] == R"({"type":"hello","version":)"s + std::to_string(v) +
      R"(,"transport":"websocket","features":{},"audio_params":{"format":"opus","sample_rate":16000,"channels":1,"frame_duration":60}})");
  assert(s.captions == 2 && s.ready_calls == 1 && s.uploads == 2 && s.replies == 1);
  assert(s.reads == 28);
}

void refusals() {
  std::vector<std::string> invalid = {
      "{}", "[]", "false", welcome + "trailing"s, welcome + "\0junk"s,
      std::string(max_message + 1, 'a'), std::string(500, '['),
      R"({"type":"hello","type":"hello","transport":"websocket"})",
      R"({"type":"tts","state":"start"})"};
  for (auto part : {"websocket", "opus", "24000", "local-01", "60"}) {
    std::string bad(welcome);
    bad.replace(bad.find(part), strlen(part), "!");
    invalid.push_back(bad);
  }
  invalid.push_back(R"({"type":"hello","transport":"websocket","audio_params":{"channels":2}})");
  invalid.push_back(R"({"type":"hello","transport":"websocket","version":2})");
  invalid.push_back(R"({"type":"hello","transport":"websocket","audio_params":{"sample_rate":44100}})");
  invalid.push_back(R"({"type":"hello","transport":"websocket","audio_params":{"frame_duration":20}})");
  invalid.push_back(R"({"type":"hello","transport":"websocket","session_id":"a\u0000b"})");
  for (const auto &bad : invalid) {
    Simulation s;
    s.inbound = [&](Frame &f) { Simulation::deliver(f, bad); };
    assert(s.run() == "XiaoZhi protocol error");
    assert(!s.encoder && !s.ready_calls && !s.reads && !s.uploads);
  }
  for (auto bad : {welcome, R"({"type":"error"})",
                   R"({"type":"stt","session_id":"foreign","text":"hello"})"}) {
    Simulation s;
    s.inbound = [&](Frame &f) { Simulation::deliver(f, s.ticks == 1 ? welcome : bad); };
    assert(s.run() == "XiaoZhi protocol error" && !s.captions && !s.uploads);
  }
  Simulation minimal;
  minimal.inbound = [&](Frame &f) {
    Simulation::deliver(f, minimal.ticks == 1 ? R"({"type":"hello","transport":"websocket"})" :
                                              R"({"type":"goodbye"})");
  };
  assert(minimal.run() == "XiaoZhi ended" && minimal.sent.size() == 2);
  assert(minimal.sent[1] == R"({"type":"listen","state":"start","mode":"auto"})");
  Simulation timeout, stop, mute, disconnect, early, write, audio, stalled;
  assert(timeout.run() == "XiaoZhi timed out" && !timeout.reads);
  stop.inbound = [](Frame &f) { if (!f.size) Simulation::deliver(f, welcome); };
  stop.during_encode = [&] { stop.stopped = true; };
  assert(stop.run() == "XiaoZhi disconnected" && !stop.uploads);
  mute.inbound = [&](Frame &f) {
    if (mute.ticks == 1) Simulation::deliver(f, welcome);
    if (mute.ticks == 20) mute.epoch = 4;
    if (mute.uploads) mute.stopped = true;
  };
  mute.during_encode = [&] { if (!mute.epoch) mute.epoch = 3; };
  assert(mute.run() == "XiaoZhi disconnected" && mute.uploads == 1 && mute.reads == 30);
  disconnect.inbound = [](Frame &f) { f.kind = Frame::Closed; };
  assert(disconnect.run() == "XiaoZhi disconnected" && !disconnect.reads);
  early.inbound = [](Frame &f) { f.kind = Frame::Audio; f.size = 10; };
  assert(early.run() == "XiaoZhi invalid audio" && !early.reads);
  write.fail_write = true;
  assert(write.run() == "XiaoZhi unavailable" && !write.reads);
  audio.fail_audio = true;
  audio.inbound = [](Frame &f) { Simulation::deliver(f, welcome); };
  assert(audio.run() == "XiaoZhi audio unavailable" && !audio.ready_calls);
  stalled.inbound = [&](Frame &f) {
    if (stalled.ticks == 1) Simulation::deliver(f, welcome);
    if (stalled.ticks == 2) stalled.elapsed += 90001;
  };
  assert(stalled.run() == "XiaoZhi timed out" && !stalled.uploads);
}

void profile() {
  DeviceProfile p;
  assert(!p.parse());
  strcpy(p.url, "wss://test.invalid:8443/xiaozhi/v1/");
  assert(!p.parse());
  strcpy(p.client, "00000000-0000-4000-8000-000000000001");
  strcpy(p.token, "Bearer example");
  p.version = 3;
  assert(p.parse() && p.endpoint.port == 8443 && p.endpoint.version == 3);
  assert(!strcmp(p.endpoint.host, "test.invalid") && !strcmp(p.endpoint.path, "/xiaozhi/v1/"));
  assert(!strcmp(p.endpoint.token, "example"));
  strcpy(p.url, "wss://test.invalid/v1/");
  p.version = 0;
  p.token[0] = 0;
  assert(p.parse() && p.endpoint.port == 443 && p.endpoint.version == 1 && !*p.endpoint.token);
  for (auto v : {-1, 4}) {
    p.version = v;
    assert(!p.parse() && !p.endpoint.host);
  }
  p.version = 1;
  for (auto t : {"Bearer ", "Basic example", "bad\r\nAuthorization: bad"}) {
    strcpy(p.token, t);
    assert(!p.parse());
  }
  p.token[0] = 0;
  for (auto url : {"ws://test.invalid/", "https://test.invalid/", "wss://name@host/",
                   "wss://host:0/", "wss://host:65536/", "wss://host:/", "wss://host",
                   "wss://host:garbage/v1/", "wss://host/#frag", "wss:///bad", "wss://host/a b"}) {
    strcpy(p.url, url);
    assert(!p.parse() && !p.endpoint.host);
  }
}

void routing() {
  VoiceRoute route;
  route.init(false);
  assert(route.allow_preconnect() && !route.select(true) && !route.selected());
  route.init(true, true);
  assert(route.selected() && route.needs_setup() && !route.allow_preconnect());
  assert(!route.begin() && !route.busy && route.selected());
  assert(route.select(false) && route.begin());
  assert(!route.select(true));
  route.busy = false;
  assert(route.select(true) && !route.begin());
  route.init(true);
  assert(route.begin() && !route.needs_setup() && !route.begin());
  route.busy = false;
  assert(!route.allow_preconnect() && route.selected());
  int openai = 0;
  auto primary = [&] { ++openai; };
  auto other = [&] {
    assert(!route.select(false));
    Simulation failure;
    failure.fail_write = true;
    assert(failure.run() == "XiaoZhi unavailable");
  };
  route.busy = true;
  route.dispatch(primary, other);
  assert(route.selected() && !route.select(false) && !openai);
  route.busy = false;
  assert(route.select(false) && !openai && !route.allow_preconnect());
  route.busy = true;
  route.dispatch(primary, other);
  assert(!route.select(true) && openai == 1);
  route.busy = false;
  assert(route.select(true) && openai == 1);
}

void framing() {
  char h[640];
  const uint8_t mac[6] = {0, 1, 2, 3, 4, 255};
  Endpoint e{"test.invalid", "/v1/", "local-client", "example", 443, 1};
  assert(headers(e, mac, h));
  assert(!strcmp(h, "Protocol-Version: 1\r\nDevice-Id: 00:01:02:03:04:ff\r\n"
                    "Client-Id: local-client\r\nAuthorization: Bearer example\r\n"));
  e.token = "";
  assert(headers(e, mac, h) && !strstr(h, "Authorization"));
  e.token = "bad\r\nHeader:";
  assert(!headers(e, mac, h));
  e.token = "";
  e.host = "ws://test.invalid";
  assert(!headers(e, mac, h));
  e.host = "test.invalid";
  e.path = "/\n";
  assert(!headers(e, mac, h));
  uint8_t p[16]{};
  for (int v : {2, 3}) {
    const int size = prefix(v) + 600;
    pack(p, v, 600, 0xabcdef10);
    if (v == 2) assert(p[8] == 0xab && p[11] == 0x10 && p[14] == 2 && p[15] == 88);
    assert(valid_audio(p, v, size));
    assert(!valid_audio(p, v, 1) && !valid_audio(p, v, size + 1));
    p[0] = 1;
    assert(!valid_audio(p, v, size));
  }
  assert(!valid_audio(p, 1, 0) && !valid_audio(p, 1, max_audio + 1));
}
} // namespace

int main() {
  profile();
  routing();
  framing();
  for (unsigned v : {1, 2, 3}) round_trip(v);
  refusals();
  puts("Voice routing, WSS headers, v1/v2/v3 Opus conversations and refusal cases passed");
}
