#!/usr/bin/env python3
"""
TankView 2.0 — Phase 18 Unattended Hardware Reliability & 72-Hour Soak Logger

Captures serial [BENCH], [WIFI_DIAG], [TASKS_3S], and reset events from a connected
TankView 2.0 ESP32 WITHOUT toggling DTR/RTS (zero unintended resets), and optionally
polls GET /api/v1/status over HTTPS/HTTP to record end-to-end network availability.

Usage:
  python scripts/hw_soak_logger.py --port COM3 --duration-hours 72 --out soak_72h.csv
  python scripts/hw_soak_logger.py --port COM3 --duration-hours 72 --url https://192.168.0.2 --out soak_72h.csv
"""

import argparse
import csv
import datetime
import re
import ssl
import time
import urllib.request

try:
    import serial
except ImportError:
    raise SystemExit("pyserial is required (pip install pyserial or use PlatformIO's python.exe)")


BENCH_RE = re.compile(
    r"\[BENCH\]\s+Up=(\d+)s\s+Heap=(\d+)B\s+MinHeap=(\d+)B\s+Block=(\d+)B\s+"
    r"Frag=(\d+)%\s+MinStack=(\d+)B\s+Press=(\S+)\s+Prof=(\S+)\s+Ready=(\S+)\s+"
    r"WiFi=(\S+)\s+BLE=(\S+)\s+Web=(\S+)\s+RelayOn=(\S+)"
)


def poll_url(url: str) -> str:
    if not url:
        return "SKIP"
    ctx = ssl._create_unverified_context()
    try:
        req = urllib.request.Request(url.rstrip("/") + "/api/v1/status", headers={"Connection": "close"})
        with urllib.request.urlopen(req, context=ctx, timeout=5) as r:
            return str(r.status)
    except Exception as exc:
        return f"ERR:{type(exc).__name__}"


def main() -> None:
    ap = argparse.ArgumentParser(description="TankView 2.0 Phase 18 72-hour hardware soak logger")
    ap.add_argument("--port", default="COM3", help="Serial port (e.g., COM3 or /dev/ttyUSB0)")
    ap.add_argument("--baud", type=int, default=115200, help="Serial baud rate")
    ap.add_argument("--duration-hours", type=float, default=72.0, help="Target soak duration in hours")
    ap.add_argument("--url", default="", help="Optional device base URL (e.g., https://192.168.0.2)")
    ap.add_argument("--poll-interval-sec", type=int, default=60, help="HTTP/HTTPS poll interval in seconds")
    ap.add_argument("--out", default="soak_report.csv", help="Output CSV path")
    args = ap.parse_args()

    ser = serial.Serial()
    ser.port = args.port
    ser.baudrate = args.baud
    ser.timeout = 0.25
    ser.dtr = False
    ser.rts = False
    ser.open()

    start_ts = time.time()
    end_ts = start_ts + (args.duration_hours * 3600.0)
    last_poll_ts = 0.0
    unexpected_resets = 0
    wdt_events = 0
    alloc_failures = 0
    min_heap_seen = None
    min_block_seen = None
    min_stack_seen = None
    last_up = -1

    with open(args.out, "w", newline="", encoding="utf-8") as fp:
        writer = csv.writer(fp)
        writer.writerow([
            "utc_iso", "uptime_s", "heap_b", "min_heap_b", "largest_block_b", "frag_pct",
            "min_stack_b", "pressure", "profile", "readiness", "wifi", "ble", "web",
            "relay_on", "http_status", "unexpected_resets", "wdt_events", "alloc_failures",
        ])
        print(f"[SOAK] Logging {args.port} for {args.duration_hours:.2f} h -> {args.out}", flush=True)
        buf = ""
        try:
            while time.time() < end_ts:
                raw = ser.read(1024)
                if raw:
                    buf += raw.decode("utf-8", errors="replace")
                    while "\n" in buf:
                        line, buf = buf.split("\n", 1)
                        line = line.strip()
                        if not line:
                            continue
                        if "task_wdt" in line.lower() or "wdt" in line.lower() and "reset" in line.lower():
                            wdt_events += 1
                        if "alloc_failed" in line.lower() or "-0x7f00" in line.lower() or "oom" in line.lower():
                            alloc_failures += 1
                        m = BENCH_RE.search(line)
                        if m:
                            up_s = int(m.group(1))
                            heap_b = int(m.group(2))
                            min_heap_b = int(m.group(3))
                            block_b = int(m.group(4))
                            frag_pct = int(m.group(5))
                            min_stack_b = int(m.group(6))
                            if last_up > 0 and up_s < last_up:
                                unexpected_resets += 1
                            last_up = up_s
                            min_heap_seen = min_heap_b if min_heap_seen is None else min(min_heap_seen, min_heap_b)
                            min_block_seen = block_b if min_block_seen is None else min(min_block_seen, block_b)
                            min_stack_seen = min_stack_b if min_stack_seen is None else min(min_stack_seen, min_stack_b)

                            http_st = "SKIP"
                            now = time.time()
                            if args.url and (now - last_poll_ts) >= args.poll_interval_sec:
                                last_poll_ts = now
                                http_st = poll_url(args.url)

                            utc = datetime.datetime.now(datetime.timezone.utc).isoformat()
                            writer.writerow([
                                utc, up_s, heap_b, min_heap_b, block_b, frag_pct, min_stack_b,
                                m.group(7), m.group(8), m.group(9), m.group(10), m.group(11),
                                m.group(12), m.group(13), http_st, unexpected_resets, wdt_events,
                                alloc_failures,
                            ])
                            fp.flush()
        except KeyboardInterrupt:
            print("\n[SOAK] Interrupted by operator.", flush=True)
        finally:
            ser.close()

    elapsed_h = (time.time() - start_ts) / 3600.0
    print(
        f"[SOAK SUMMARY] Elapsed={elapsed_h:.2f}h MinHeap={min_heap_seen}B "
        f"MinBlock={min_block_seen}B MinStack={min_stack_seen}B "
        f"UnexpectedResets={unexpected_resets} WdtEvents={wdt_events} AllocFailures={alloc_failures}",
        flush=True,
    )


if __name__ == "__main__":
    main()
