#pragma once
#include <stdint.h>

// Compatible extension of heartbeat report (Out byte 0 == 1).
// Header: 1,'V','L',1,percent,flags; byte 62 = sum(bytes 0..61).
// Flags: bit 0 = data valid; bit 1 = muted. Display telemetry only.
struct PcVolumeState {
  uint32_t stamp = 0;
  uint8_t level = 0;
  bool valid = false;
  bool muted = false;
  bool route_supported = false;
  uint8_t route = 0;
  bool direct_control = false;
  bool browser_scroll = false;
};

static constexpr uint32_t PC_VOLUME_TIMEOUT_MS = 2500;
static inline bool pc_volume_decode(const uint8_t *r, uint32_t now, PcVolumeState &state) {
  if (r[0] != 1 || r[1] != 'V' || r[2] != 'L' || r[3] != 1 || r[4] > 100 || (r[5] & ~3)) return false;
  uint8_t sum = 0;
  for (int i = 0; i < 62; i++) sum += r[i];
  if (sum != r[62]) return false;
  state.stamp = now;
  state.level = r[4];
  state.valid = (r[5] & 1) != 0;
  state.muted = (r[5] & 2) != 0;
  state.route_supported = r[6] == 1 && r[7] <= 3;
  state.route = state.route_supported ? r[7] : 0;
  state.direct_control = r[8] == 1;
  state.browser_scroll = r[9] == 1;
  return true;
}

static inline bool pc_volume_fresh(const PcVolumeState &state, uint32_t now) {
  return state.valid && (uint32_t)(now - state.stamp) < PC_VOLUME_TIMEOUT_MS;
}

