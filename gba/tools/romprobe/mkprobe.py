# usage: mkprobe.py probe.gba out.gba size_mb  -- pads the probe ROM with the test pattern
import struct, sys
d = bytearray(open(sys.argv[1], 'rb').read()); size = int(sys.argv[3]) << 20
start = (len(d) + 0x3ffff) & ~0x3ffff
d += b'\0' * (start - len(d))
i = d.find(struct.pack('<I', 0x42524f50)); assert i >= 0
d[i+4:i+12] = struct.pack('<II', start, size)
words = [(o * 2654435761 ^ 0x5eed1234) & 0xffffffff for o in range(start, size, 4)]
d += struct.pack('<%dI' % len(words), *words)
open(sys.argv[2], 'wb').write(d)
