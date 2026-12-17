# Database

PostgreSQL stores devices, wake-to-sleep sessions, and active-use intervals.

## `devices`

| Column | Type | Details |
|---|---|---|
| `id` | UUID | Primary key; device identifier |
| `created_at` | TIMESTAMPTZ | Required; defaults to `now()` |

## `sessions`

One row per device session. A session can have no intervals.

| Column | Type | Details |
|---|---|---|
| `id` | UUID | Primary key; session identifier |
| `device_id` | UUID | Required; references `devices.id` |
| `start_time` | TIMESTAMPTZ | Optional; must be present together with `end_time` |
| `end_time` | TIMESTAMPTZ | Optional; must not precede `start_time` |
| `duration_ms` | BIGINT | Required; non-negative duration in milliseconds |

`(device_id, id)` is also unique.

## `intervals`

One row per completed active-use interval. The primary key allows multiple intervals per session, numbered from zero.

| Column | Type | Details |
|---|---|---|
| `device_id` | UUID | Required; identifies the device |
| `session_id` | UUID | Required; references the session with the same `device_id` |
| `interval_index` | INTEGER | Required; zero-based index within the session |
| `stylus_id` | SMALLINT | Required; non-negative stylus identifier |
| `start_time` | TIMESTAMPTZ | Optional; must be present together with `end_time` |
| `end_time` | TIMESTAMPTZ | Optional; must not precede `start_time` |
| `duration_ms` | BIGINT | Required; non-negative duration in milliseconds |

Primary key: `(device_id, session_id, interval_index)`. The composite foreign key references `(sessions.device_id, sessions.id)`.