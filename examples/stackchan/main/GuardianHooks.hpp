// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <cstdint>

// Optional native integration for the standard StackChan app. Only the
// three status / open-review tools in MotionPolicy.hpp reach tool(). The
// host interface deliberately contains no way to approve or sign.
namespace guardian {
#ifdef STACKCHAN_GUARDIAN
// App task. Consume only commands belonging to the attached module.
void start();
void poll();
bool command(const char *line);
uint32_t seconds();

// Display task, called under the LVGL lock.
void init_view();
void draw();
bool reviewing();
bool owns(void *target);

// Local bounded work only. Return stable, non-sensitive strings or nullptr.
// Discard stale notices while asleep. Never begin a voice session here.
const char *event(bool awake);
const char *tool(const char *name, const char *args);
#else
inline void start() {}
inline void poll() {}
inline bool command(const char *) { return false; }
inline void init_view() {}
inline void draw() {}
inline bool reviewing() { return false; }
inline bool owns(void *) { return false; }
#endif
} // namespace guardian
