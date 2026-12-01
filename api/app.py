"""Authenticated FastAPI ingestion endpoint for ESP32 usage reports."""

from __future__ import annotations

import hmac
import os
from contextlib import asynccontextmanager
from datetime import datetime
from typing import Annotated
from uuid import UUID

import psycopg
from fastapi import Depends, FastAPI, Header, HTTPException, status
from pydantic import BaseModel, ConfigDict, Field, model_validator


DATABASE_URL = os.environ.get("DATABASE_URL", "postgresql://needle:needle@localhost:5432/needle")
API_TOKEN = os.environ.get("API_TOKEN", "")


# Request schema for one active-use interval; UTC fields are omitted when time was unavailable.
class IntervalReport(BaseModel):
    model_config = ConfigDict(extra="forbid")

    stylus_id: int = Field(ge=0, le=255)
    interval_index: int = Field(ge=0)
    start_time: datetime | None = None
    end_time: datetime | None = None
    duration_ms: int = Field(ge=0)

    # Require UTC endpoints as a pair, and validate their order when present.
    @model_validator(mode="after")
    def validate_timestamps(self):
        if (self.start_time is None) != (self.end_time is None):
            raise ValueError("interval timestamps must both be present or both be omitted")
        if self.start_time is not None:
            for value in (self.start_time, self.end_time):
                if value.tzinfo is None or value.utcoffset() is None:
                    raise ValueError("timestamps must include a timezone")
            if self.end_time < self.start_time:
                raise ValueError("end_time must not precede start_time")
        return self


# Request schema for one wake-to-sleep device session.
class SessionReport(BaseModel):
    model_config = ConfigDict(extra="forbid")

    id: UUID
    start_time: datetime | None = None
    end_time: datetime | None = None
    duration_ms: int = Field(ge=0)
    intervals: list[IntervalReport]

    # Require UTC endpoints as a pair, and validate their order when present.
    @model_validator(mode="after")
    def validate_timestamps(self):
        if (self.start_time is None) != (self.end_time is None):
            raise ValueError("session timestamps must both be present or both be omitted")
        if self.start_time is not None:
            for value in (self.start_time, self.end_time):
                if value.tzinfo is None or value.utcoffset() is None:
                    raise ValueError("timestamps must include a timezone")
            if self.end_time < self.start_time:
                raise ValueError("end_time must not precede start_time")
        return self


# Top-level body accepted by the ingestion endpoint.
class Report(BaseModel):
    model_config = ConfigDict(extra="forbid")

    device_id: UUID
    sessions: list[SessionReport] = Field(min_length=1)


# Database schema returned after the report transaction commits.
class Acknowledgement(BaseModel):
    committed_sessions: int
    committed_intervals: int


# Open a PostgreSQL connection using the configured connection string.
def db_connection():
    return psycopg.connect(DATABASE_URL)


# Create or migrate the tables needed to persist devices, sessions, and intervals.
def initialize_database() -> None:
    with db_connection() as conn:
        conn.execute("""
            CREATE TABLE IF NOT EXISTS devices (
                id UUID PRIMARY KEY,
                created_at TIMESTAMPTZ NOT NULL DEFAULT now()
            )
        """)
        conn.execute("""
            CREATE TABLE IF NOT EXISTS sessions (
                id UUID PRIMARY KEY,
                device_id UUID NOT NULL REFERENCES devices(id),
                start_time TIMESTAMPTZ,
                end_time TIMESTAMPTZ,
                duration_ms BIGINT NOT NULL CHECK (duration_ms >= 0),
                CHECK ((start_time IS NULL) = (end_time IS NULL)),
                CHECK (start_time IS NULL OR end_time >= start_time),
                UNIQUE (device_id, id)
            )
        """)
        conn.execute("""
            CREATE TABLE IF NOT EXISTS intervals (
                device_id UUID NOT NULL,
                session_id UUID NOT NULL,
                interval_index INTEGER NOT NULL CHECK (interval_index >= 0),
                stylus_id SMALLINT NOT NULL CHECK (stylus_id >= 0),
                start_time TIMESTAMPTZ,
                end_time TIMESTAMPTZ,
                duration_ms BIGINT NOT NULL CHECK (duration_ms >= 0),
                CHECK ((start_time IS NULL) = (end_time IS NULL)),
                CHECK (start_time IS NULL OR end_time >= start_time),
                PRIMARY KEY (device_id, session_id, interval_index),
                FOREIGN KEY (device_id, session_id) REFERENCES sessions(device_id, id)
            )
        """)
        # Migrate databases created by the first implementation, where timestamp columns were mandatory.
        conn.execute("ALTER TABLE sessions ALTER COLUMN start_time DROP NOT NULL")
        conn.execute("ALTER TABLE sessions ALTER COLUMN end_time DROP NOT NULL")
        conn.execute("ALTER TABLE sessions ADD COLUMN IF NOT EXISTS duration_ms BIGINT NOT NULL DEFAULT 0")
        conn.execute("ALTER TABLE sessions DROP CONSTRAINT IF EXISTS sessions_optional_time_pair")
        conn.execute("""
            ALTER TABLE sessions ADD CONSTRAINT sessions_optional_time_pair
            CHECK ((start_time IS NULL) = (end_time IS NULL))
        """)
        conn.execute("ALTER TABLE intervals DROP CONSTRAINT IF EXISTS intervals_pkey")
        conn.execute("ALTER TABLE intervals ALTER COLUMN start_time DROP NOT NULL")
        conn.execute("ALTER TABLE intervals ALTER COLUMN end_time DROP NOT NULL")
        conn.execute("ALTER TABLE intervals ADD COLUMN IF NOT EXISTS interval_index INTEGER")
        conn.execute("""
            WITH numbered AS (
                SELECT ctid,
                       row_number() OVER (
                           PARTITION BY device_id, session_id
                           ORDER BY start_time NULLS LAST, end_time NULLS LAST, stylus_id
                       ) - 1 AS interval_index
                FROM intervals
                WHERE interval_index IS NULL
            )
            UPDATE intervals AS target
            SET interval_index = numbered.interval_index
            FROM numbered
            WHERE target.ctid = numbered.ctid
        """)
        conn.execute("ALTER TABLE intervals ALTER COLUMN interval_index SET NOT NULL")
        conn.execute("ALTER TABLE intervals DROP CONSTRAINT IF EXISTS intervals_optional_time_pair")
        conn.execute("""
            ALTER TABLE intervals ADD CONSTRAINT intervals_optional_time_pair
            CHECK ((start_time IS NULL) = (end_time IS NULL))
        """)
        conn.execute("""
            ALTER TABLE intervals ADD CONSTRAINT intervals_pkey
            PRIMARY KEY (device_id, session_id, interval_index)
        """)


# Initialize PostgreSQL before serving requests and close the app lifespan cleanly.
@asynccontextmanager
async def lifespan(_: FastAPI):
    initialize_database()
    yield


# FastAPI app instance exposed to Uvicorn.
app = FastAPI(title="Neulatuntimittari ingestion API", lifespan=lifespan)


# Require a valid bearer token before accepting a report.
def authenticate(authorization: Annotated[str | None, Header()] = None) -> None:
    if not API_TOKEN:
        raise HTTPException(status_code=503, detail="API_TOKEN is not configured")
    expected = f"Bearer {API_TOKEN}"
    if authorization is None or not hmac.compare_digest(authorization, expected):
        raise HTTPException(status_code=status.HTTP_401_UNAUTHORIZED, detail="invalid bearer token")


# Verify API and database availability for health checks.
@app.get("/health")
def health():
    with db_connection() as conn:
        conn.execute("SELECT 1")
    return {"status": "ok"}


# Validate, deduplicate, and transactionally persist one device report.
@app.post("/v1/reports", response_model=Acknowledgement, dependencies=[Depends(authenticate)])
def ingest(report: Report):
    committed_sessions = 0
    committed_intervals = 0

    try:
        with db_connection() as conn:
            conn.execute("INSERT INTO devices (id) VALUES (%s) ON CONFLICT (id) DO NOTHING", (report.device_id,))
            for session in report.sessions:
                inserted = conn.execute(
                    """INSERT INTO sessions (id, device_id, start_time, end_time, duration_ms)
                       VALUES (%s, %s, %s, %s, %s)
                       ON CONFLICT (id) DO NOTHING
                       RETURNING id""",
                    (session.id, report.device_id, session.start_time, session.end_time, session.duration_ms),
                ).fetchone()

                existing = conn.execute(
                    "SELECT device_id, start_time, end_time, duration_ms FROM sessions WHERE id = %s",
                    (session.id,),
                ).fetchone()
                if existing != (report.device_id, session.start_time, session.end_time, session.duration_ms):
                    raise HTTPException(status_code=409, detail="session ID conflicts with stored data")
                if inserted:
                    committed_sessions += 1

                for interval in session.intervals:
                    inserted_interval = conn.execute(
                        """INSERT INTO intervals
                           (device_id, session_id, interval_index, stylus_id, start_time, end_time, duration_ms)
                           VALUES (%s, %s, %s, %s, %s, %s, %s)
                           ON CONFLICT (device_id, session_id, interval_index) DO NOTHING
                           RETURNING session_id""",
                        (report.device_id, session.id, interval.interval_index, interval.stylus_id,
                         interval.start_time, interval.end_time, interval.duration_ms),
                    ).fetchone()
                    stored = conn.execute(
                        """SELECT stylus_id, start_time, end_time, duration_ms FROM intervals
                           WHERE device_id = %s AND session_id = %s AND interval_index = %s""",
                        (report.device_id, session.id, interval.interval_index),
                    ).fetchone()
                    if stored != (interval.stylus_id, interval.start_time, interval.end_time, interval.duration_ms):
                        raise HTTPException(status_code=409, detail="interval key conflicts with stored data")
                    if inserted_interval:
                        committed_intervals += 1
    except HTTPException:
        raise
    except psycopg.Error as exc:
        raise HTTPException(status_code=503, detail="database transaction failed") from exc

    # psycopg's connection context has committed successfully before the acknowledgment is returned.
    return Acknowledgement(
        committed_sessions=committed_sessions,
        committed_intervals=committed_intervals,
    )
