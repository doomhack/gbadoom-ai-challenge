#!/usr/bin/env python3
"""Turn mgba_harness -p samples into a per-function profile.
Usage: profile.py samples.bin game.elf [top_n]
       profile.py -c FUNC lr.bin samples.bin game.elf [top_n]   (callers of a leaf function)"""
import bisect, collections, os, struct, subprocess, sys

args = sys.argv[1:]
callers_of = None
if "-c" in args:       # -c FUNC LRFILE: who calls FUNC (by link register, so for leaf functions)
    i = args.index("-c"); callers_of, lr_path = args[i + 1], args[i + 2]; del args[i:i + 3]
samples_path, elf = args[0], args[1]
top = int(args[2]) if len(args) > 2 else 40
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
def name_of(pc):
    i = bisect.bisect_right(starts, pc) - 1
    if i >= 0 and (pc < syms[i][0] + syms[i][1] or (syms[i][1] == 0 and pc < syms[i][0] + 256)):
        return syms[i][2]
    return "?"
if callers_of:
    lrs = open(lr_path, "rb").read()
    c = collections.Counter()
    for (pc,), (lr,) in zip(struct.iter_unpack("<I", data), struct.iter_unpack("<I", lrs)):
        if name_of(pc & ~1) == callers_of:
            c[name_of(lr & ~1)] += 1
    total = sum(c.values())
    print(f"{total} samples in {callers_of}, by caller (link register)")
    for name, n in c.most_common(top):
        print(f"{100.0 * n / total:6.2f}%  {name}")
    sys.exit(0)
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
