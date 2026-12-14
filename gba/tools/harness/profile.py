#!/usr/bin/env python3
"""Turn mgba_harness -p samples into a per-function profile.
Usage: profile.py samples.bin game.elf [top_n]"""
import bisect, collections, os, struct, subprocess, sys

samples_path, elf = sys.argv[1], sys.argv[2]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 40
prefix = os.path.join(os.environ.get("DEVKITARM", "/opt/devkitpro/devkitARM"), "bin", "arm-none-eabi-")
syms = []
for line in subprocess.run([prefix + "nm", "-C", "-S", "--defined-only", elf], capture_output=True, text=True).stdout.splitlines():
    parts = line.split(None, 3)
    if len(parts) == 3 and parts[1] in "tTwW":
        parts = [parts[0], "0", parts[1], parts[2]]
    if len(parts) == 4 and parts[2] in "tTwW":
        syms.append((int(parts[0], 16) & ~1, int(parts[1], 16), parts[3]))
syms.sort()
starts = [s[0] for s in syms]
data = open(samples_path, "rb").read()
counts = collections.Counter()
for (pc,) in struct.iter_unpack("<I", data):
    i = bisect.bisect_right(starts, pc) - 1
    name = "?"
    if i >= 0 and (pc < syms[i][0] + syms[i][1] or (syms[i][1] == 0 and pc < syms[i][0] + 256)):
        name = syms[i][2]
    elif 0x06000000 <= pc < 0x07000000:
        name = "<vram>"
    elif pc < 0x4000:
        name = "<bios>"
    counts[name] += 1
total = sum(counts.values())
print(f"{total} samples")
iw = sum(n for name, n in counts.items() if name != "?" and any(s[2] == name and 0x03000000 <= s[0] < 0x03008000 for s in syms[:0]))
for name, n in counts.most_common(top):
    print(f"{100.0 * n / total:6.2f}%  {name}")
