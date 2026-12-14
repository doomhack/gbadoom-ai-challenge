#!/usr/bin/env python3
"""FPS and 1% lows from an mgba_harness -c log, counted like Zak's mgba-profiler: page flips when the
game page-flips, otherwise picture changes.
Usage: fps.py log [first_frame [last_frame]]    (frames are 59.7275 Hz VBlanks)"""
import sys
VBLANK_HZ = 16777216 / 280896
lines = [l.split() for l in open(sys.argv[1])]
first = int(sys.argv[2]) if len(sys.argv) > 2 else 0
last = int(sys.argv[3]) if len(sys.argv) > 3 else max(int(n) for _, n in lines)
flips = [int(n) for k, n in lines if k == "F" and first <= int(n) <= last]
changes = [int(n) for k, n in lines if k == "C" and first <= int(n) <= last]
ev = flips if flips else changes
if len(ev) < 2:
    sys.exit("not enough frames")
avg = len(ev) * VBLANK_HZ / (last - first + 1)
gaps = sorted((b - a for a, b in zip(ev, ev[1:])), reverse=True)
worst = gaps[:max(1, len(gaps) // 100)]
low1 = VBLANK_HZ / (sum(worst) / len(worst))
print(f"{'flips' if flips else 'changes'}: {len(ev)} frames in {last - first + 1} VBlanks: "
      f"avg {avg:.2f} fps, 1% low {low1:.2f} fps")
