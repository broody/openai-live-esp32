// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cJSON.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

namespace xiaozhi {
// The board always uses TLS, with hostname verification and the IDF CA bundle.
// Separate fields deliberately exclude scheme changes and redirect handling.
struct Endpoint {
  const char *host, *path, *client, *token;
  unsigned port, version;
};
inline bool identifier(const char *s, size_t limit) {
  return s && *s && strlen(s) <= limit &&
         strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == strlen(s);
}
inline bool headers(const Endpoint &e, const uint8_t mac[6], char (&out)[640]) {
  if (!identifier(e.host, 100) || !identifier(e.client, 64) ||
      !e.port || e.port > 65535 || !e.version || e.version > 3 ||
      !e.path || *e.path != '/' || strlen(e.path) > 100 ||
      !e.token || strlen(e.token) > 384) return false;
  for (const char *s : {e.path, e.token})
    for (; *s; ++s)
      if (*s <= ' ' || *s >= 127) return false;
  const int n = snprintf(out, sizeof(out),
      "Protocol-Version: %u\r\nDevice-Id: %02x:%02x:%02x:%02x:%02x:%02x\r\n"
      "Client-Id: %s\r\n%s%s%s",
      e.version, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], e.client,
      *e.token ? "Authorization: Bearer " : "", e.token, *e.token ? "\r\n" : "");
  return n > 0 && size_t(n) < sizeof(out);
}

constexpr int max_audio = 1500, max_message = 4096;
struct Frame {
  enum Kind { None, Text, Audio, Closed } kind{};
  int size{};
  uint8_t data[max_message + 1]{};
};

inline int prefix(unsigned version) {
  return version == 2 ? 16 : version == 3 ? 4 : 0;
}
inline void pack(uint8_t *p, unsigned version, unsigned length, uint32_t ms) {
  if (version == 1) return;
  const int h = prefix(version);
  memset(p, 0, h);
  if (version == 2) {
    p[1] = 2;
    for (int i = 0; i < 4; ++i) p[11 - i] = uint8_t(ms >> (8 * i));
  }
  p[h - 2] = uint8_t(length >> 8);
  p[h - 1] = uint8_t(length);
}
inline bool valid_audio(const uint8_t *p, unsigned version, int size) {
  const int h = prefix(version), n = size - h;
  if (n <= 0 || n > max_audio) return false;
  if (!h) return true;
  if ((p[h - 2] << 8 | p[h - 1]) != n) return false;
  if (version == 3) return !p[0] && !p[1];
  return !p[0] && p[1] == 2 && !p[2] && !p[3] && !p[12] && !p[13];
}

// Bound recursion before cJSON touches untrusted traffic on the control stack.
inline bool shallow(const char *s) {
  bool quoted = false;
  int depth = 0;
  for (; *s; ++s) {
    if (*s == '\\' && quoted && s[1]) { ++s; continue; }
    if (*s == '"') quoted = !quoted;
    if (quoted) continue;
    if ((*s == '{' || *s == '[') && ++depth > 8) return false;
    if ((*s == '}' || *s == ']') && --depth < 0) return false;
  }
  return !quoted && !depth;
}
inline bool unique(const cJSON *o) {
  if (!cJSON_IsObject(o)) return false;
  int count = 0;
  for (auto *f = o->child; f; f = f->next) {
    if (++count > 32) return false;
    for (auto *g = o->child; g != f; g = g->next)
      if (!strcmp(f->string, g->string)) return false;
  }
  return true;
}
inline const cJSON *field(const cJSON *o, const char *key) {
  return cJSON_GetObjectItemCaseSensitive(o, key);
}
inline const char *string(const cJSON *o, const char *key) {
  return cJSON_GetStringValue(field(o, key));
}
inline bool is(const cJSON *o, const char *key, const char *value) {
  const char *s = string(o, key);
  return s && !strcmp(s, value);
}
inline bool number(const cJSON *o, const char *key, unsigned value) {
  auto *f = field(o, key);
  return cJSON_IsNumber(f) && f->valuedouble == value;
}

enum class Event { Invalid, Ready, Speaking, Resume, Caption, Ignore, End };
class Protocol {
  const unsigned version;
  char session[65]{};
  bool accepted = false;

public:
  bool speaking = false;
  explicit Protocol(unsigned v) : version(v) {}
  bool ready() const { return accepted; }

  template<class Transport> bool hello(Transport &ws) const {
    char text[224];
    snprintf(text, sizeof(text),
        R"({"type":"hello","version":%u,"transport":"websocket","features":{},)"
        R"("audio_params":{"format":"opus","sample_rate":16000,"channels":1,"frame_duration":60}})",
        version);
    return ws.text(text);
  }
  template<class Transport> bool listen(Transport &ws) const {
    char text[192];
    if (session[0])
      snprintf(text, sizeof(text),
          R"({"session_id":"%s","type":"listen","state":"start","mode":"auto"})", session);
    else
      strcpy(text, R"({"type":"listen","state":"start","mode":"auto"})");
    return ws.text(text);
  }
  template<class Caption> Event receive(Frame &frame, Caption caption) {
    if (frame.size < 1 || frame.size > max_message) return Event::Invalid;
    auto *s = reinterpret_cast<char *>(frame.data);
    s[frame.size] = 0;
    if (int(strlen(s)) != frame.size || strstr(s, "\\u0000") || !shallow(s))
      return Event::Invalid;
    std::unique_ptr<cJSON, decltype(&cJSON_Delete)> root(
        cJSON_ParseWithOpts(s, nullptr, true), cJSON_Delete);
    const auto *o = root.get();
    if (!unique(o) || !string(o, "type")) return Event::Invalid;
    if (!ready()) {
      const auto *a = field(o, "audio_params");
      const auto *id = string(o, "session_id");
      if (!is(o, "type", "hello") || !is(o, "transport", "websocket") ||
          (field(o, "session_id") && !identifier(id, sizeof(session) - 1)) ||
          (field(o, "version") && !number(o, "version", version)))
        return Event::Invalid;
      // XiaoZhi permits a minimal hello. Omitted values retain the Opus
      // defaults offered by this client. Each call owns a fresh WSS socket.
      if (a && (!unique(a) || (field(a, "format") && !is(a, "format", "opus")) ||
                (field(a, "channels") && !number(a, "channels", 1)) ||
                (field(a, "frame_duration") && !number(a, "frame_duration", 60)) ||
                (field(a, "sample_rate") && !number(a, "sample_rate", 24000) &&
                 !number(a, "sample_rate", 16000))))
        return Event::Invalid;
      if (id) strcpy(session, id);
      accepted = true;
      return Event::Ready;
    }
    if ((field(o, "session_id") && !is(o, "session_id", session)) ||
        is(o, "type", "hello") || is(o, "type", "error")) return Event::Invalid;
    if (is(o, "type", "goodbye")) return Event::End;
    // Keep service content out of the guardian, local tools and console.
    const bool user = is(o, "type", "stt");
    const bool tts = is(o, "type", "tts");
    if (tts && is(o, "state", "start")) {
      speaking = true;
      return Event::Speaking;
    }
    if (tts && is(o, "state", "stop") && speaking) {
      speaking = false;
      return Event::Resume;
    }
    if (user || (tts && speaking && is(o, "state", "sentence_start"))) {
      const auto *line = string(o, "text");
      if (line && *line && strlen(line) <= 512) {
        caption(user, line);
        return Event::Caption;
      }
    }
    return Event::Ignore;
  }
};
} // namespace xiaozhi
