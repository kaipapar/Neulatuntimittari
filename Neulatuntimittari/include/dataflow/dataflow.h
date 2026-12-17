// Public interface for collecting and uploading ESP32 session/interval reports.
#pragma once

#include <stdint.h>

namespace dataflow {
struct OutboxStatus {
  uint8_t code; // 0=error, 1=empty, 2=pending
  uint16_t queued_sessions;
};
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
// Latest successful NTP sync as a Unix timestamp in seconds, or 0 if never synced.
int64_t last_sync_epoch_seconds();
// Read the persistent upload queue state and queued session count.
OutboxStatus outbox_status();
}
