# ESP32 → FastAPI → PostgreSQL data flow

This adds a small ingestion service and an ESP32 upload path. Reports contain a persistent device UUID and one or more sessions. A session has a UUID, `duration_ms`, optional UTC start/end timestamps, and active intervals with a stable `interval_index`, stylus ID, `duration_ms`, and optional UTC start/end timestamps. If the device has no UTC anchor for a completed session, it omits timestamp fields and uploads the counter data once Wi-Fi and the API are available. No UTC values are fabricated. Retries are deduplicated by `(device_id, session_id, interval_index)`.

Example with synchronized time:

```json
{
  "device_id": "550e8400-e29b-41d4-a716-446655440000",
  "sessions": [{
    "id": "0f8fad5b-d9cb-469f-a165-70867728950e",
    "start_time": "2026-10-27T17:15:00Z",
    "end_time": "2026-10-27T18:10:00Z",
    "duration_ms": 3300000,
    "intervals": [{
      "interval_index": 0,
      "stylus_id": 3,
      "start_time": "2026-10-27T17:15:00Z",
      "end_time": "2026-10-27T17:52:30Z",
      "duration_ms": 2250000
    }]
  }]
}
```

When UTC is unknown, the session and interval `start_time`/`end_time` keys are omitted while their `duration_ms` counters remain. The e-paper display shows a small Wi-Fi icon; a diagonal slash indicates that the device is disconnected.

Counter-only example:

```json
{
  "device_id": "550e8400-e29b-41d4-a716-446655440000",
  "sessions": [{
    "id": "0f8fad5b-d9cb-469f-a165-70867728950e",
    "duration_ms": 3300000,
    "intervals": [{
      "interval_index": 0,
      "stylus_id": 3,
      "duration_ms": 2250000
    }]
  }]
}
```

## Server

1. Copy `.env.example` to `.env` and set strong values for `POSTGRES_PASSWORD` and `API_TOKEN`.
2. Run `docker compose up --build -d`.
3. Check `http://localhost:8000/health`.

The API is `POST /v1/reports`, authenticated with `Authorization: Bearer <API_TOKEN>`. PostgreSQL writes for a report happen in one transaction. The API returns HTTP 200 only after that transaction commits. Duplicate report data is accepted idempotently; conflicting data for an existing session/interval key returns HTTP 409.

## ESP32

Copy `Neulatuntimittari/include/dataflow/config.h.example` to `Neulatuntimittari/include/dataflow/config.h` and set the Wi-Fi name/password, API URL, and same API token. The API URL must use an address reachable from the ESP32, not `localhost`.

The device UUID is stored in ESP32 NVS/Preferences. Completed reports are persisted in LittleFS at `/outbox.json`; the device removes that file only after a successful HTTP 200 acknowledgment with a valid response body. Retries reuse the same device/session IDs and interval values.

The firmware synchronizes UTC via NTP and maps monotonic event times onto the UTC anchor, so intervals that began before sync can be timestamped when sync succeeds later in the same awake session. If no time sync succeeds before session close, it queues the session and interval counters without timestamp fields. Those reports can still be uploaded and analyzed by duration.

The existing per-stylus CSV totals remain in place. This integration adds interval reporting alongside those totals.
