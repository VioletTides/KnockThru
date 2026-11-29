#!/usr/bin/env python3
"""List headset acceleration spikes in a KnockThru detector recording.

Usage: python3 -I scripts/headset_spikes.py FILE.csv.gz [--min 25] [--every N] [--no-controllers]

Each line is one headset spike: time, linear spike (m/s^2, |dv|/dt between
consecutive changed samples), the largest rotation spike within +-10 ms
(rad/s^2, |dw|/dt), headset speed 30 ms before and after (m/s), how far the
head's velocity goes from its own trend across the spike (m/s, what finger_jolt
sets), and the largest controller spike within +-40 ms (blank with
--no-controllers). Spikes closer than 80 ms merge. --every N keeps every Nth
headset row, to simulate a slower pose read. The last lines give min, median,
max per column.

To record a new file on the Frame (a finger tapping the side of the headset):
    knockthru --detect --save finger.csv --seconds 60
then gzip finger.csv and pass it here.
"""
import argparse
import bisect
import csv
import gzip
import math
import statistics

MERGE_S = 0.08


def load(path):
    rows = {"hmd": [], "left": [], "right": []}
    with gzip.open(path, "rt", newline="") as f:
        for r in csv.DictReader(f):
            if r["valid"] == "1":
                rows[r["device"]].append(
                    (float(r["t_s"]), tuple(float(r[k]) for k in ("vx", "vy", "vz")),
                     tuple(float(r[k]) for k in ("wx", "wy", "wz"))))
    return rows


def spikes(rows, axis):
    """(t, |d|/dt) between consecutive rows whose vector (axis 1 = v, 2 = w) changed."""
    out, last = [], None
    for row in rows:
        if last and row[axis] != last[axis] and row[0] > last[0]:
            out.append((row[0], math.dist(row[axis], last[axis]) / (row[0] - last[0])))
        if not last or row[axis] != last[axis]:
            last = row
    return out


def peak_within(series, times, t, window):
    lo = bisect.bisect_left(times, t - window)
    hi = bisect.bisect_right(times, t + window)
    return max((a for _, a in series[lo:hi]), default=0.0)


def speed_at(rows, times, t):
    i = min(bisect.bisect_left(times, t), len(rows) - 1)
    return math.hypot(*rows[i][1])


def velocity_at(rows, times, t):
    return rows[min(bisect.bisect_left(times, t), len(rows) - 1)][1]


def trend_jolt(rows, times, t, step=0.04):
    """How far the velocity 40 ms after `t` is from where the trend over the
    80 ms before it predicts, as KnockDetector::trend_jolt does."""
    far, near, after = (velocity_at(rows, times, t + off) for off in (-3 * step, -step, step))
    return math.dist(after, [near[k] + (near[k] - far[k]) for k in range(3)])


def merged_peaks(series, minimum):
    out = []
    for t, a in series:
        if a < minimum:
            continue
        if out and t - out[-1][0] < MERGE_S:
            if a > out[-1][1]:
                out[-1] = (t, a)
        else:
            out.append((t, a))
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument("file")
    p.add_argument("--min", type=float, default=25)
    p.add_argument("--every", type=int, default=1)
    p.add_argument("--no-controllers", action="store_true")
    args = p.parse_args()

    rows = load(args.file)
    hmd = rows["hmd"][:: args.every]
    times = [r[0] for r in hmd]
    linear = spikes(hmd, 1)
    spin = spikes(hmd, 2)
    spin_t = [t for t, _ in spin]
    ctrl = sorted(s for d in ("left", "right") for s in spikes(rows[d], 1))
    ctrl_t = [t for t, _ in ctrl]

    table = []
    for t, a in merged_peaks(linear, args.min):
        line = [t, a, peak_within(spin, spin_t, t, 0.010),
                speed_at(hmd, times, t - 0.03), speed_at(hmd, times, t + 0.03),
                trend_jolt(hmd, times, t),
                None if args.no_controllers else peak_within(ctrl, ctrl_t, t, 0.040)]
        table.append(line)
        print("t=%9.3f  linear=%7.1f  spin=%7.1f  before=%.2f  after=%.2f  jolt=%.3f  ctrl=%s"
              % (*line[:6], "" if line[6] is None else "%.1f" % line[6]))

    print("%d spikes >= %g" % (len(table), args.min))
    for i, name in enumerate(("linear", "spin", "before", "after", "jolt", "ctrl")):
        col = [r[i + 1] for r in table if r[i + 1] is not None]
        if col:
            print("%-7s min=%.2f median=%.2f max=%.2f" % (name, min(col), statistics.median(col), max(col)))


main()
