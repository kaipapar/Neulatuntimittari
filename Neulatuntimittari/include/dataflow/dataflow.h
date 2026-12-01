// Public interface for collecting and uploading ESP32 session/interval reports.
#pragma once

#include <stdint.h>

namespace dataflow {
// Start a session for this wake and attempt time sync plus delivery of older reports.
void begin_session();
// Begin tracking an active interval for the selected stylus.
void begin_interval(uint8_t stylus_id, int64_t monotonic_start_ms);
// Close and persist the currently tracked interval.
void end_interval(int64_t monotonic_end_ms, uint64_t duration_ms);
// Finalize and queue the session, including timestamps only when a UTC anchor exists.
void finish_session(int64_t monotonic_end_ms);
// Return whether the device currently has a Wi-Fi link.
bool wifi_connected();
}
