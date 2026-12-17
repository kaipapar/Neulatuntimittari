// Capture session intervals, map monotonic ticks to UTC when available, and upload the LittleFS outbox.
#include "dataflow/dataflow.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_timer.h>
#include <esp_random.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <debug_serial.h>

#if __has_include("dataflow/config.h")
#include "dataflow/config.h"
#else
#define NEULA_WIFI_SSID ""
#define NEULA_WIFI_PASSWORD ""
#define NEULA_API_URL ""
#define NEULA_API_TOKEN ""
#endif

namespace {
constexpr char OUTBOX_PATH[] = "/outbox.json";
constexpr char OUTBOX_TMP_PATH[] = "/outbox.tmp";
constexpr char SESSION_DRAFT_PATH[] = "/active-session.json";
constexpr char SESSION_DRAFT_TMP_PATH[] = "/active-session.tmp";
constexpr uint32_t WIFI_TIMEOUT_MS = 10000;
constexpr uint32_t NTP_TIMEOUT_MS = 8000;

String deviceId;
String sessionId;
int64_t sessionStartMs = 0;
int64_t sessionEndMs = 0;
int64_t clockAnchorMonotonicMs = 0;
int64_t clockAnchorEpochMs = 0;
bool clockReady = false;
JsonDocument currentIntervals;

// Return the current boot's monotonic clock in milliseconds.
int64_t monotonic_ms() {
  return static_cast<int64_t>(esp_timer_get_time() / 1000);
}

// Generate an RFC 4122 version-4 UUID for a device or session identifier.
String make_uuid() {
  uint8_t bytes[16];
  esp_fill_random(bytes, sizeof(bytes));
  bytes[6] = (bytes[6] & 0x0F) | 0x40;
  bytes[8] = (bytes[8] & 0x3F) | 0x80;
  char out[37];
  snprintf(out, sizeof(out),
           "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
           bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7],
           bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]);
  return String(out);
}

// Convert a boot-relative monotonic tick into an ISO-8601 UTC timestamp using the NTP anchor.
String utc_iso8601(int64_t monotonicMs) {
  const int64_t epochMs = clockAnchorEpochMs + monotonicMs - clockAnchorMonotonicMs;
  time_t seconds = static_cast<time_t>(epochMs / 1000);
  int millisPart = static_cast<int>(epochMs % 1000);
  if (millisPart < 0) millisPart += 1000;
  struct tm utc;
  gmtime_r(&seconds, &utc);
  char out[32];
  snprintf(out, sizeof(out), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
           utc.tm_year + 1900, utc.tm_mon + 1, utc.tm_mday,
           utc.tm_hour, utc.tm_min, utc.tm_sec, millisPart);
  return String(out);
}

// Connect to the configured access point within a bounded wait.
bool connect_wifi() {
  if (strlen(NEULA_WIFI_SSID) == 0) {
    DebugPrintln("dataflow.cpp: Wi-Fi SSID is not configured");
    return false;
  }
  int lastStatus = static_cast<int>(WiFi.status());
  if (lastStatus == WL_CONNECTED) {
    DebugPrintln("dataflow.cpp: Wi-Fi already connected");
    DebugPrintPair("dataflow.cpp: Wi-Fi IP: ", WiFi.localIP());
    DebugPrintPair("dataflow.cpp: Wi-Fi RSSI: ", WiFi.RSSI());
    return true;
  }

  DebugPrintPair("dataflow.cpp: Wi-Fi initial status: ", lastStatus);
  WiFi.mode(WIFI_STA);
  WiFi.begin(NEULA_WIFI_SSID, NEULA_WIFI_PASSWORD);
  DebugPrintln("dataflow.cpp: Starting Wi-Fi connection");
  const uint32_t wifiStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - wifiStart < WIFI_TIMEOUT_MS) {
    delay(100);
    const int status = static_cast<int>(WiFi.status());
    if (status != lastStatus) {
      DebugPrintPair("dataflow.cpp: Wi-Fi status changed: ", status);
      lastStatus = status;
    }
  }

  const int status = static_cast<int>(WiFi.status());
  if (status == WL_CONNECTED) {
    DebugPrintln("dataflow.cpp: Wi-Fi connected");
    DebugPrintPair("dataflow.cpp: Wi-Fi IP: ", WiFi.localIP());
    DebugPrintPair("dataflow.cpp: Wi-Fi RSSI: ", WiFi.RSSI());
    return true;
  }

  DebugPrintPair("dataflow.cpp: Wi-Fi connection timed out; final status: ", status);
  DebugPrintPair("dataflow.cpp: Wi-Fi connection elapsed ms: ", millis() - wifiStart);
  return false;
}

// Synchronize UTC and record the monotonic/epoch pair used to date this session's events.
bool synchronize_clock() {
  if (!connect_wifi()) return false;
  configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
  const uint32_t ntpStart = millis();
  time_t now = 0;
  while (millis() - ntpStart < NTP_TIMEOUT_MS) {
    time(&now);
    if (now >= 1700000000) {
      clockAnchorMonotonicMs = monotonic_ms();
      clockAnchorEpochMs = static_cast<int64_t>(now) * 1000;
      clockReady = true;
      Preferences preferences;
      preferences.begin("neula", false);
      preferences.putLong64("last_sync", static_cast<int64_t>(now));
      preferences.end();
      return true;
    }
    delay(100);
  }
  return false;
}

// Atomically replace the queued report file with the updated JSON batch.
bool save_outbox(JsonDocument &outbox) {
  File file = LittleFS.open(OUTBOX_TMP_PATH, "w");
  if (!file) return false;
  const size_t written = serializeJson(outbox, file);
  file.flush();
  file.close();
  if (written == 0) return false;
  return LittleFS.rename(OUTBOX_TMP_PATH, OUTBOX_PATH);
}

// Persist the in-progress session so completed counters survive a reset before session close.
bool save_session_draft() {
  JsonDocument draft;
  draft["device_id"] = deviceId;
  draft["id"] = sessionId;
  draft["start_tick_ms"] = sessionStartMs;
  draft["end_tick_ms"] = sessionEndMs;
  draft["intervals"] = currentIntervals;
  File file = LittleFS.open(SESSION_DRAFT_TMP_PATH, "w");
  if (!file) return false;
  const size_t written = serializeJson(draft, file);
  file.flush();
  file.close();
  return written > 0 && LittleFS.rename(SESSION_DRAFT_TMP_PATH, SESSION_DRAFT_PATH);
}

// Load the queued batch, or initialize an empty batch for this device.
bool load_outbox(JsonDocument &outbox) {
  if (!LittleFS.exists(OUTBOX_PATH)) {
    outbox["device_id"] = deviceId;
    outbox["sessions"].to<JsonArray>();
    return true;
  }
  File file = LittleFS.open(OUTBOX_PATH, "r");
  if (!file) return false;
  DeserializationError error = deserializeJson(outbox, file);
  file.close();
  return !error && outbox["device_id"] == deviceId && outbox["sessions"].is<JsonArray>();
}

// Post queued sessions and remove the file only after a valid post-commit API acknowledgment.
bool upload_outbox() {
  if (strlen(NEULA_API_URL) == 0 || strlen(NEULA_API_TOKEN) == 0) return false;
  if (!connect_wifi()) return false;
  JsonDocument outbox;
  if (!load_outbox(outbox)) return false;
  JsonArray sessions = outbox["sessions"].as<JsonArray>();
  if (sessions.isNull() || sessions.size() == 0) return true;

  String body;
  serializeJson(outbox, body);
  HTTPClient http;
  if (!http.begin(NEULA_API_URL)) return false;
  http.setTimeout(8000);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", String("Bearer ") + NEULA_API_TOKEN);
  const int status = http.POST(body);
  String response = status > 0 ? http.getString() : String();
  http.end();
  if (status != 200) return false;

  JsonDocument ack;
  if (deserializeJson(ack, response) || !ack["committed_sessions"].is<int>() ||
      !ack["committed_intervals"].is<int>()) return false;

  // The endpoint returns only after PostgreSQL commits; remove the batch after that acknowledgment.
  if (LittleFS.exists(OUTBOX_PATH) && !LittleFS.remove(OUTBOX_PATH)) return false;
  return true;
}
}

namespace dataflow {
// Load or create the persistent device ID, create this wake's session, sync time, and retry queued data.
void begin_session() {
  Preferences preferences;
  preferences.begin("neula", false);
  deviceId = preferences.getString("device_id", "");
  if (deviceId.length() == 0) {
    deviceId = make_uuid();
    preferences.putString("device_id", deviceId);
  }
  preferences.end();

  sessionId = make_uuid();
  sessionStartMs = monotonic_ms();
  sessionEndMs = 0;
  currentIntervals.clear();
  // Keep data from a previous interrupted boot instead of overwriting it.
  if (LittleFS.exists(SESSION_DRAFT_PATH)) {
    String unresolvedPath = String("/unresolved-") + sessionId + ".json";
    LittleFS.rename(SESSION_DRAFT_PATH, unresolvedPath);
  }
  save_session_draft();
  synchronize_clock();
  upload_outbox();
}

// Start an interval and record its stylus and monotonic start tick.
void begin_interval(uint8_t stylusId, int64_t monotonicStartMs) {
  JsonObject interval = currentIntervals.to<JsonArray>().add<JsonObject>();
  interval["stylus_id"] = stylusId;
  interval["start_tick_ms"] = monotonicStartMs;
  save_session_draft();
}

// Close the current interval and persist its duration and monotonic end tick.
void end_interval(int64_t monotonicEndMs, uint64_t durationMs) {
  JsonArray intervals = currentIntervals.as<JsonArray>();
  if (intervals.isNull() || intervals.size() == 0) return;
  JsonObject interval = intervals[intervals.size() - 1];
  interval["end_tick_ms"] = monotonicEndMs;
  interval["duration_ms"] = durationMs;
  save_session_draft();
}

// Queue this session with UTC timestamps when known, or counters only when UTC is unavailable.
void finish_session(int64_t monotonicEndMs) {
  sessionEndMs = monotonicEndMs;
  save_session_draft();
  // A retry at session close may synchronize time after intervals were recorded.
  if (!clockReady) synchronize_clock();

  JsonDocument outbox;
  if (!load_outbox(outbox)) return;
  JsonObject session = outbox["sessions"].as<JsonArray>().add<JsonObject>();
  session["id"] = sessionId;
  session["duration_ms"] = static_cast<uint64_t>(monotonicEndMs - sessionStartMs);
  if (clockReady) {
    session["start_time"] = utc_iso8601(sessionStartMs);
    session["end_time"] = utc_iso8601(monotonicEndMs);
  }
  JsonArray intervals = session["intervals"].to<JsonArray>();
  uint32_t intervalIndex = 0;
  for (JsonObjectConst source : currentIntervals.as<JsonArray>()) {
    if (!source["end_tick_ms"].is<int64_t>()) continue;
    JsonObject interval = intervals.add<JsonObject>();
    interval["interval_index"] = intervalIndex++;
    interval["stylus_id"] = source["stylus_id"];
    if (clockReady) {
      interval["start_time"] = utc_iso8601(source["start_tick_ms"].as<int64_t>());
      interval["end_time"] = utc_iso8601(source["end_tick_ms"].as<int64_t>());
    }
    interval["duration_ms"] = source["duration_ms"];
  }
  if (save_outbox(outbox)) {
    LittleFS.remove(SESSION_DRAFT_PATH);
    upload_outbox();
  }
}

// Report the current Wi-Fi link state for the e-paper status indicator.
bool wifi_connected() {
  return WiFi.status() == WL_CONNECTED;
}

int64_t last_sync_epoch_seconds() {
  Preferences preferences;
  preferences.begin("neula", true);
  const int64_t timestamp = preferences.getLong64("last_sync", 0);
  preferences.end();
  return timestamp;
}

OutboxStatus outbox_status() {
  OutboxStatus result = {0, 0};
  File root = LittleFS.open("/");
  if (!root) return result;
  root.close();
  if (!LittleFS.exists(OUTBOX_PATH)) {
    result.code = 1;
    return result;
  }

  File file = LittleFS.open(OUTBOX_PATH, "r");
  if (!file) return result;
  JsonDocument outbox;
  const DeserializationError error = deserializeJson(outbox, file);
  file.close();
  if (error) return result;
  const String outboxDeviceId = outbox["device_id"].as<String>();
  if (outboxDeviceId != deviceId || !outbox["sessions"].is<JsonArray>()) return result;

  const size_t count = outbox["sessions"].as<JsonArray>().size();
  if (count > UINT16_MAX) return result;
  result.queued_sessions = static_cast<uint16_t>(count);
  result.code = count == 0 ? 1 : 2;
  return result;
}
}
