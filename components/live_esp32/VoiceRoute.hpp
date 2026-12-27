// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <atomic>

// One gate covers queued starts, diagnostics, media and teardown. A selection
// never queues work, and a session has exactly one destination even on failure.
class VoiceRoute {
  bool dual = false, missing = false;
  std::atomic<bool> alternate{false};

public:
  std::atomic<bool> busy{false};

  void init(bool enabled, bool setup_needed = false) {
    missing = enabled && setup_needed;
    dual = enabled;
    alternate = enabled;
  }
  bool allow_preconnect() const { return !dual; }
  bool selected() const { return alternate.load(); }

  bool needs_setup() const { return missing; }
  bool begin() {
    bool idle = false;
    if (!busy.compare_exchange_strong(idle, true)) return false;
    if (!selected() || !missing) return true;
    busy = false;
    return false;
  }

  bool select(bool value, void (*changed)() = nullptr) {
    bool idle = false;
    if (!dual || !busy.compare_exchange_strong(idle, true)) return false;
    if (alternate.exchange(value) != value && changed) changed();
    busy = false;
    return true;
  }

  template<class Primary, class Alternate>
  void dispatch(Primary primary, Alternate other) const {
    if (selected()) other();
    else primary();
  }
};
