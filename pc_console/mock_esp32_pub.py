#!/usr/bin/env python3
"""Giả lập ESP32: phát sensor/student và phản hồi config/set qua MQTT."""
import argparse
import json
import math
import random
import time
from datetime import datetime

import paho.mqtt.client as mqtt

PREFIX = "khtn/daq_giahuy"
STUDENTS = (
    ("23207064", "BuiGiaHuy"),
    ("23207077", "Lê Phan Thanh Liêm"),
    ("23207062", "Nguyễn Việt Hùng"),
)


def parse_args():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="broker.emqx.io")
    parser.add_argument("--port", type=int, default=1883)
    parser.add_argument("--prefix", default=PREFIX)
    parser.add_argument("--interval", type=float, default=1.0)
    return parser.parse_args()


def main():
    args = parse_args()
    if args.interval <= 0:
        raise SystemExit("--interval phải lớn hơn 0")
    prefix = args.prefix.rstrip("/")
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=f"daq_mock_{random.randrange(1_000_000):06d}")
    config = {"period_ms": 1000, "temp_thresh": 35.0}

    def on_connect(client, userdata, flags, reason_code, properties):
        if reason_code.is_failure:
            print(f"MQTT connect failed: {reason_code}", flush=True)
            return
        client.subscribe(f"{prefix}/config/set", qos=1)
        print(f"Connected to {args.host}; subscribed to {prefix}/config/set", flush=True)

    def on_message(client, userdata, message):
        try:
            data = json.loads(message.payload)
            req_id = data["req_id"]
            valid = (isinstance(req_id, int) and not isinstance(req_id, bool) and 1 <= req_id <= 255
                     and isinstance(data.get("period_ms"), int) and 200 <= data["period_ms"] <= 10000
                     and isinstance(data.get("temp_thresh"), (int, float))
                     and isinstance(data.get("save_flash"), bool))
            for key in ("ntc_gain", "ntc_offset", "ldr_gain", "ldr_offset"):
                valid = valid and isinstance(data.get(key), (int, float)) and math.isfinite(data[key]) and -327.68 <= data[key] <= 327.67
            valid = valid and isinstance(data.get("ema_alpha"), int) and 1 <= data["ema_alpha"] <= 100
            if valid:
                config.update(period_ms=data["period_ms"], temp_thresh=data["temp_thresh"])
            reply = {"req_id": req_id, "status": "OK" if valid else "NACK", "err_code": 0 if valid else 2,
                     "saved_flash": bool(valid and data["save_flash"])}
        except (ValueError, TypeError, KeyError, json.JSONDecodeError):
            print("Ignored malformed config/set", flush=True)
            return
        client.publish(f"{prefix}/config/ack", json.dumps(reply), qos=1, retain=False)
        print(f"config/set -> config/ack: {reply}", flush=True)

    client.on_connect = on_connect
    client.on_message = on_message
    client.connect(args.host, args.port, keepalive=60)
    client.loop_start()
    try:
        seq = 0
        while True:
            seq = (seq + 1) % 256
            t = time.monotonic()
            temp = round(29 + 3 * math.sin(t / 12), 2)
            light = round(55 + 30 * math.sin(t / 8), 1)
            sensor = {"seq": seq, "ntc_raw": int(1900 + 180 * math.sin(t / 12)), "ntc_cal": temp,
                      "ldr_raw": int(1800 + 500 * math.sin(t / 8)), "ldr_pct": light,
                      "dht_temp": round(28 + 1.4 * math.sin(t / 15), 1), "dht_humi": round(65 + 8 * math.sin(t / 17), 1),
                      "alarm": 1 if temp > config["temp_thresh"] else 0, "period_ms": config["period_ms"]}
            if client.is_connected():
                client.publish(f"{prefix}/sensor", json.dumps(sensor), qos=0, retain=False)
                if seq % 5 == 1:
                    for offset, (student_id, name) in enumerate(STUDENTS):
                        student = {"seq": (seq + offset) % 256, "id": student_id, "name": name,
                                   "rssi": random.randint(-70, -45)}
                        client.publish(f"{prefix}/student", json.dumps(student, ensure_ascii=False),
                                       qos=0, retain=False)
                print(f"{datetime.now().isoformat(timespec='seconds')} sensor seq={seq} temp={temp}", flush=True)
            time.sleep(args.interval)
    except KeyboardInterrupt:
        print("Stopped", flush=True)
    finally:
        client.loop_stop()
        client.disconnect()


if __name__ == "__main__":
    main()
