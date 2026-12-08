#!/usr/bin/env python3
"""Lưu MQTT sensor/student vào SQLite; xuất CSV bằng lệnh export."""
import argparse
import csv
import json
import sqlite3
from datetime import datetime, timezone
from pathlib import Path

import paho.mqtt.client as mqtt

PREFIX = "khtn/daq_giahuy"
DEFAULT_DB = Path(__file__).with_name("daq_history.db")
SENSOR_FIELDS = ("seq", "ntc_raw", "ntc_cal", "ldr_raw", "ldr_pct", "dht_temp", "dht_humi", "alarm", "period_ms")
STUDENT_FIELDS = ("seq", "id", "name", "rssi")


def init_db(conn):
    conn.execute("PRAGMA journal_mode=WAL")
    conn.execute("CREATE TABLE IF NOT EXISTS sensor (row_id INTEGER PRIMARY KEY, received_at TEXT NOT NULL, seq INTEGER, ntc_raw INTEGER, ntc_cal REAL, ldr_raw INTEGER, ldr_pct REAL, dht_temp REAL, dht_humi REAL, alarm INTEGER, period_ms INTEGER)")
    conn.execute("CREATE TABLE IF NOT EXISTS student (row_id INTEGER PRIMARY KEY, received_at TEXT NOT NULL, seq INTEGER, id TEXT, name TEXT, rssi INTEGER)")
    conn.commit()


def store_message(conn, kind, data):
    fields = SENSOR_FIELDS if kind == "sensor" else STUDENT_FIELDS
    if not isinstance(data, dict) or any(field not in data for field in fields):
        raise ValueError("missing JSON fields")
    placeholders = ",".join("?" for _ in fields)
    columns = ",".join(fields)
    conn.execute(f"INSERT INTO {kind} (received_at,{columns}) VALUES (?,{placeholders})",
                 (datetime.now(timezone.utc).isoformat(timespec="seconds"), *(data[field] for field in fields)))
    conn.commit()


def export_csv(conn, kind, output):
    columns = ("received_at", *(SENSOR_FIELDS if kind == "sensor" else STUDENT_FIELDS))
    with open(output, "w", newline="", encoding="utf-8-sig") as file:
        writer = csv.writer(file)
        writer.writerow(columns)
        writer.writerows(conn.execute(f"SELECT {','.join(columns)} FROM {kind} ORDER BY row_id"))
    print(f"Exported {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db", type=Path, default=DEFAULT_DB)
    sub = parser.add_subparsers(dest="command", required=True)
    listen = sub.add_parser("listen", help="Nghe MQTT và lưu vào SQLite")
    listen.add_argument("--host", default="broker.emqx.io")
    listen.add_argument("--port", type=int, default=1883)
    listen.add_argument("--prefix", default=PREFIX)
    export = sub.add_parser("export", help="Xuất lịch sử thành CSV")
    export.add_argument("kind", choices=("sensor", "student"))
    export.add_argument("output", type=Path)
    args = parser.parse_args()
    conn = sqlite3.connect(args.db)
    init_db(conn)
    if args.command == "export":
        export_csv(conn, args.kind, args.output)
        conn.close()
        return
    prefix = args.prefix.rstrip("/")
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)

    def on_connect(client, userdata, flags, reason_code, properties):
        if reason_code.is_failure:
            print(f"MQTT connect failed: {reason_code}", flush=True)
            return
        client.subscribe([(f"{prefix}/sensor", 0), (f"{prefix}/student", 0)])
        print(f"Listening to {prefix}/sensor and {prefix}/student", flush=True)

    def on_message(client, userdata, message):
        kind = message.topic.rsplit("/", 1)[-1]
        try:
            data = json.loads(message.payload)
            store_message(conn, kind, data)
            print(f"Saved {kind} seq={data['seq']}", flush=True)
        except (ValueError, TypeError, KeyError, sqlite3.Error) as exc:
            print(f"Ignored invalid {kind} message: {exc}", flush=True)

    client.on_connect = on_connect
    client.on_message = on_message
    try:
        client.connect(args.host, args.port, keepalive=60)
        client.loop_forever()
    except KeyboardInterrupt:
        print("Stopped", flush=True)
    finally:
        client.disconnect()
        conn.close()


if __name__ == "__main__":
    main()
