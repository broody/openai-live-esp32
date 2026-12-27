// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "XiaoZhiProtocol.hpp"

namespace xiaozhi {
// Only the robot owns this storage. Pointers in endpoint refer to these
// buffers for the lifetime of the app. No copying, discovery or persistence.
class DeviceProfile {
  char host[101]{};

public:
  char url[216]{}, client[65]{}, token[392]{};
  int32_t version = 1;
  Endpoint endpoint{};
  DeviceProfile() = default;
  DeviceProfile(const DeviceProfile &) = delete;
  DeviceProfile &operator=(const DeviceProfile &) = delete;

  bool parse() {
    endpoint = {};
    if (strncmp(url, "wss://", 6) || version < 0 || version > 3) return false;
    const char *name = url + 6;
    const char *path = strchr(name, '/');
    if (!path || strchr(path, '#') || strchr(path, '\\')) return false;
    const char *end = name + strcspn(name, ":/");
    const size_t len = end - name;
    if (!len || len >= sizeof(host)) return false;
    memcpy(host, name, len);
    host[len] = 0;
    if (host[0] == '.' || host[len - 1] == '.' || strstr(host, "..") ||
        strchr(host, '_') || !identifier(host, 100)) return false;
    unsigned port = 443;
    if (*end == ':') {
      port = 0;
      for (++end; end < path; ++end) {
        if (*end < '0' || *end > '9') return false;
        port = port * 10 + unsigned(*end - '0');
        if (port > 65535) return false;
      }
      if (!port) return false;
    }
    const bool bearer = !strncmp(token, "Bearer ", 7);
    if (bearer && !token[7]) return false;
    const char *raw = bearer ? token + 7 : token;
    Endpoint candidate{host, path, client, raw, port, version ? unsigned(version) : 1u};
    char check[640];
    const uint8_t dummy[6]{};
    const bool ok = headers(candidate, dummy, check);
    for (volatile char &byte : check) byte = 0;
    if (ok) endpoint = candidate;
    return ok;
  }
};
} // namespace xiaozhi
