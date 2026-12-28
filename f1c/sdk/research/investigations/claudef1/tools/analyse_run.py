"""Summarise a Telemetry recording made with record_telemetry.py.

Usage: python analyse_run.py RUN.jsonl [--every 3] [--radius-front 0.282 --radius-rear 0.365]
Prints, for each race attempt (session_generation), the player's state every N seconds.
Tyre radii are used to turn wheel speeds (rad/s) into slip %; defaults are the 1965 Honda RA272.
"""
import argparse
import json
from collections import defaultdict

ap = argparse.ArgumentParser()
ap.add_argument("run")
ap.add_argument("--every", type=float, default=3.0)
ap.add_argument("--radius-front", type=float, default=0.282)
ap.add_argument("--radius-rear", type=float, default=0.365)
a = ap.parse_args()

runs = defaultdict(list)
last = None
for line in open(a.run, encoding="utf-8", errors="replace"):
    try:
        d = json.loads(line)
    except ValueError:
        continue
    if d.get("ty") != 7:  # race sessions only
        continue
    if not 0 <= (d.get("st") or 0) < 1e6:  # ~1e9 = the game's "no time" placeholder after a session
        continue
    me = next((c for c in d.get("c") or [] if c.get("id") == 0), None)
    key = (d.get("session_generation"), d.get("st"))
    if not me or key == last:
        continue
    last = key
    runs[d.get("session_generation")].append((d, me))

for gen, frames in runs.items():
    vmax = max(me.get("s", 0) for _, me in frames) * 3.6
    print(f"\n=== race attempt {gen}: {len(frames)} samples, "
          f"{frames[0][0]['st']:.0f}-{frames[-1][0]['st']:.0f} s, top speed {vmax:.1f} km/h")
    print("   time   km/h   rpm g  thr  brk | brake temp FL/FR/RL/RR | disc RL/RR | rear slip% | tyres avg F/R | oil/water")
    nxt = -1.0
    for d, me in frames:
        if d["st"] < nxt:
            continue
        nxt = d["st"] + a.every
        p = d.get("pch", {})
        v = me.get("s", 0)
        ws = p.get("ws", [0, 0, 0, 0])
        rear = (abs(ws[2]) + abs(ws[3])) / 2 * a.radius_rear
        slip = (rear / v - 1) * 100 if v > 3 else 0.0
        bt = "/".join("hi" if x <= -999 else f"{x:.0f}" for x in d.get("btmp", [0] * 4))  # -999 = off scale
        disc = p.get("disc", [0] * 4)
        tt = [sum(z) / 3 for z in d.get("ttmp", [[0, 0, 0]] * 4)]
        print(f"{d['st']:7.1f} {v*3.6:6.1f} {me.get('rpm',0):5} {me.get('g',0):1} {me.get('th',0):4.2f} {me.get('br',0):4.2f}"
              f" | {bt:>22} | {disc[2]:5.2f}/{disc[3]:5.2f} | {slip:9.1f} |"
              f" {(tt[0]+tt[1])/2:5.1f}/{(tt[2]+tt[3])/2:5.1f} | {d.get('otp',0):5.1f}/{d.get('wtp',0):5.1f}")
