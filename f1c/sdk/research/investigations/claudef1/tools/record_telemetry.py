"""Record live frames from the Telemetry plugin (http://127.0.0.1:8080/telemetry).

Usage: python record_telemetry.py OUTPUT.jsonl [--minutes 30] [--hz 5]
Writes one JSON frame per line. Stop early with Ctrl+C.
"""
import argparse
import time
import urllib.request

ap = argparse.ArgumentParser()
ap.add_argument("output")
ap.add_argument("--minutes", type=float, default=30.0)
ap.add_argument("--hz", type=float, default=5.0)
ap.add_argument("--url", default="http://127.0.0.1:8080/telemetry")
a = ap.parse_args()

end = time.time() + a.minutes * 60
period = 1.0 / a.hz
n = 0
with open(a.output, "w", encoding="utf-8") as out:
    try:
        while time.time() < end:
            t0 = time.time()
            try:
                with urllib.request.urlopen(a.url, timeout=1) as r:
                    out.write(r.read().decode("utf-8", "replace").replace("\n", "") + "\n")
                    n += 1
            except Exception:
                pass  # game not running yet, or a frame was missed
            time.sleep(max(0.0, period - (time.time() - t0)))
    except KeyboardInterrupt:
        pass
print(f"{n} frames written to {a.output}")
