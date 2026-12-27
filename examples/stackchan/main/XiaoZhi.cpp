// SPDX-License-Identifier: Apache-2.0
#include "XiaoZhi.hpp"

#ifdef STACKCHAN_DUAL
#include "XiaoZhiSession.hpp"
#ifdef STACKCHAN_XIAOZHI_NVS
#include "XiaoZhiProfile.hpp"
#include "nvs.h"
#else
#include "xiaozhi_config.h"
#endif
#include "AppSupport.hpp"
#include "Board.hpp"
#include "decoder/impl/esp_opus_dec.h"
#include "encoder/impl/esp_opus_enc.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_transport_ssl.h"
#include "esp_transport_ws.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace xiaozhi {
namespace {
#ifdef STACKCHAN_XIAOZHI_NVS
DeviceProfile stored;
const Endpoint &XIAOZHI = stored.endpoint;

// Read exactly the public XiaoZhi client settings once at boot. Missing or
// incompatible data never triggers provisioning, account binding or a call.
template<size_t N>
bool read_setting(nvs_handle_t handle, const char *key, char (&out)[N], bool optional = false) {
  size_t size = N;
  const auto err = nvs_get_str(handle, key, out, &size);
  if (optional && err == ESP_ERR_NVS_NOT_FOUND) return true;
  return err == ESP_OK && size && size <= N && out[size - 1] == 0 &&
         strlen(out) == size - 1;
}

bool load_profile() {
  nvs_handle_t ws;
  if (nvs_open("websocket", NVS_READONLY, &ws) != ESP_OK) return false;
  const auto v = nvs_get_i32(ws, "version", &stored.version);
  const bool ok = (v == ESP_OK || v == ESP_ERR_NVS_NOT_FOUND) &&
                  read_setting(ws, "url", stored.url) &&
                  read_setting(ws, "token", stored.token, true);
  nvs_close(ws);
  nvs_handle_t board;
  if (!ok || nvs_open("board", NVS_READONLY, &board) != ESP_OK) return false;
  const bool id = read_setting(board, "uuid", stored.client);
  nvs_close(board);
  return id && stored.parse();
}
#endif

class Socket {
  esp_transport_handle_t tls{}, ws{};
  bool send(int opcode, void *p, int n) {
    auto kind = ws_transport_opcodes_t(WS_TRANSPORT_OPCODES_FIN | opcode);
    return esp_transport_ws_send_raw(ws, kind, static_cast<char *>(p), n, 750) == n;
  }

public:
  ~Socket() {
    if (ws) {
      esp_transport_close(ws);
      esp_transport_destroy(ws);
    }
    if (tls) esp_transport_destroy(tls);
  }
  uint32_t now() const { return uint32_t(esp_timer_get_time() / 1000); }
  bool connect(const Endpoint &e) {
    uint8_t mac[6];
    char extra[640];
    if (esp_read_mac(mac, ESP_MAC_WIFI_STA) != ESP_OK || !headers(e, mac, extra))
      return false;
    // IDF 5.5 can include the full upgrade request on a write error.
    esp_log_level_set("transport_ws", ESP_LOG_NONE);
    if (esp_log_level_get("transport_ws") != ESP_LOG_NONE) return false;
    tls = esp_transport_ssl_init();
    if (!tls) return false;
    esp_transport_ssl_crt_bundle_attach(tls, esp_crt_bundle_attach);
    ws = esp_transport_ws_init(tls);
    if (!ws) return false;
    esp_transport_ws_config_t cfg{};
    cfg.ws_path = e.path;
    cfg.headers = extra;
    cfg.propagate_control_frames = true;
    return esp_transport_ws_set_config(ws, &cfg) == ESP_OK &&
           esp_transport_connect(ws, e.host, e.port, 5000) == 0 &&
           esp_transport_ws_get_upgrade_request_status(ws) == 101;
  }
  bool text(char *s) { return send(WS_TRANSPORT_OPCODES_TEXT, s, strlen(s)); }
  bool audio(uint8_t *p, int n) { return send(WS_TRANSPORT_OPCODES_BINARY, p, n); }
  void read(Frame &f, int wait_ms) {
    f.kind = Frame::Closed;
    const int available = esp_transport_poll_read(ws, wait_ms);
    if (available < 0) return;
    if (!available) { f.kind = Frame::None; return; }
    // Accept short TLS reads within a single bounded final WS frame.
    auto *data = reinterpret_cast<char *>(f.data);
    int got = esp_transport_read(ws, data, max_message, 500);
    if (got < 0 || !esp_transport_ws_get_fin_flag(ws)) return;
    const auto op = esp_transport_ws_get_read_opcode(ws);
    const int n = esp_transport_ws_get_read_payload_len(ws);
    if (n < got || n > max_message || (!got && n)) return;
    const auto start = now();
    while (got < n) {
      if (now() - start > 500) return;
      const int count = esp_transport_read(ws, data + got, n - got, 500);
      if (count <= 0) return;
      got += count;
    }
    f.size = n;
    if (op == WS_TRANSPORT_OPCODES_TEXT) f.kind = Frame::Text;
    else if (op == WS_TRANSPORT_OPCODES_BINARY) f.kind = Frame::Audio;
    else if (op == WS_TRANSPORT_OPCODES_PONG ||
             (op == WS_TRANSPORT_OPCODES_PING && send(WS_TRANSPORT_OPCODES_PONG, data, n)))
      f.kind = Frame::None;
    // Yield even on a burst of control frames with no blocking I2S operation.
    if (wait_ms && f.kind != Frame::Audio) vTaskDelay(1);
  }
};

class Media {
  void *encoder{}, *decoder{};
  bool opened = false;

public:
  ~Media() {
    if (opened) board::audio_close(nullptr);
    if (encoder) esp_opus_enc_close(encoder);
    if (decoder) esp_opus_dec_close(decoder);
  }
  bool open() {
    esp_opus_enc_config_t enc = ESP_OPUS_ENC_CONFIG_DEFAULT();
    enc.sample_rate = 16000;
    enc.channel = ESP_AUDIO_MONO;
    enc.bits_per_sample = ESP_AUDIO_BIT16;
    enc.bitrate = 24000;
    enc.frame_duration = ESP_OPUS_ENC_FRAME_DURATION_60_MS;
    enc.application_mode = ESP_OPUS_ENC_APPLICATION_VOIP;
    enc.complexity = 1;
    enc.enable_fec = enc.enable_dtx = false;
    enc.enable_vbr = true;
    esp_opus_dec_cfg_t dec = ESP_OPUS_DEC_CONFIG_DEFAULT();
    // Opus supports decoding to the board rate for both 16 and 24 kHz peers.
    dec.sample_rate = 24000;
    dec.channel = ESP_AUDIO_MONO;
    dec.frame_duration = ESP_OPUS_DEC_FRAME_DURATION_INVALID;
    dec.self_delimited = false;
    int input = 0, output = 0;
    opened = esp_opus_enc_open(&enc, sizeof(enc), &encoder) == ESP_AUDIO_ERR_OK &&
             esp_opus_enc_get_frame_size(encoder, &input, &output) == ESP_AUDIO_ERR_OK &&
             input == 1920 && output <= max_audio &&
             esp_opus_dec_open(&dec, sizeof(dec), &decoder) == ESP_AUDIO_ERR_OK &&
             board::audio_open(nullptr) == ESP_OK;
    return opened;
  }
  bool capture(int16_t *pcm) {
    return stackchan::read_audio(nullptr, pcm, 480) == ESP_OK;
  }
  int encode(int16_t *pcm, uint8_t *p, int capacity) {
    esp_audio_enc_in_frame_t in{};
    in.buffer = reinterpret_cast<uint8_t *>(pcm);
    in.len = 1920;
    esp_audio_enc_out_frame_t out{};
    out.buffer = p;
    out.len = capacity;
    return esp_opus_enc_process(encoder, &in, &out) == ESP_AUDIO_ERR_OK
               ? int(out.encoded_bytes) : -1;
  }
  bool play(uint8_t *p, int n) {
    int16_t pcm[2880];
    esp_audio_dec_in_raw_t in{};
    in.buffer = p;
    in.len = n;
    in.frame_recover = ESP_AUDIO_DEC_RECOVERY_NONE;
    esp_audio_dec_out_frame_t out{};
    out.buffer = reinterpret_cast<uint8_t *>(pcm);
    out.len = sizeof(pcm);
    esp_audio_dec_info_t info{};
    return esp_opus_dec_decode(decoder, &in, &out, &info) == ESP_AUDIO_ERR_OK &&
           out.decoded_size == 1440 * sizeof(int16_t) &&
           stackchan::write_audio(nullptr, pcm, 1440) == ESP_OK;
  }
};

const char *run(const live_alternate_control_t *control) {
  if (needs_setup()) return "XiaoZhi setup needed";
  Socket socket;
  Media media;
  if (control->cancelled() || !socket.connect(XIAOZHI)) return "XiaoZhi connection failed";
  return conversation(XIAOZHI.version, socket, media, *control);
}
} // namespace
live_alternate_fn provider() {
#ifdef STACKCHAN_XIAOZHI_NVS
  if (!load_profile()) {
    for (volatile char &byte : stored.token) byte = 0;
    for (volatile char &byte : stored.url) byte = 0;
  }
#endif
  return run;
}
bool needs_setup() { return !XIAOZHI.host || !*XIAOZHI.host; }
} // namespace xiaozhi
#else
namespace xiaozhi {
live_alternate_fn provider() { return nullptr; }
bool needs_setup() { return false; }
}
#endif
