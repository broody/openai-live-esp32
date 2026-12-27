// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "live_esp32.h"

namespace xiaozhi {
// Optional private configuration is loaded only by the board adapter.
live_alternate_fn provider();
bool needs_setup();
}
