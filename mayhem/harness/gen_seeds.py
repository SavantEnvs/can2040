#!/usr/bin/env python3
# Regenerates the committed seed corpora under mayhem/<target>/testsuite: python3 mayhem/harness/gen_seeds.py mayhem
import struct, sys, os
out = sys.argv[1]
def frame_bits(id_, dlc, data, ext=False, rtr=False):
    raw = [0]
    put = lambda v, n: raw.extend((v >> (n-1-i)) & 1 for i in range(n))
    if ext:
        put(id_ >> 18, 11); put(1,1); put(1,1); put(id_ & 0x3ffff, 18); put(int(rtr),1); put(0,2)
    else:
        put(id_, 11); put(int(rtr),1); put(0,2)
    put(dlc, 4)
    ln = 0 if rtr else min(dlc, 8)
    for b in data[:ln]: put(b, 8)
    crc = 0
    for b in raw:
        nxt = b ^ ((crc >> 14) & 1); crc = (crc << 1) & 0x7fff
        if nxt: crc ^= 0x4599
    put(crc, 15)
    line = []; run = 0; prev = None
    for b in raw:
        line.append(b); run = run + 1 if b == prev else 1; prev = b
        if run == 5: line.append(1 - prev); prev = 1 - prev; run = 1
    return [1]*11 + line + [1, 0] + [1]*11
def words(bits):
    while len(bits) % 10: bits.append(1)
    return [int(''.join(map(str, bits[i:i+10])), 2) for i in range(0, len(bits), 10)]
def rxops(ws): return b''.join(bytes([(w >> 8) & 3, w & 0xff]) for w in ws)
def msg(id_, dlc, data): return struct.pack('<II', id_, dlc) + bytes(data).ljust(8, b'\0')
frames = [
  frame_bits(0x123, 2, [0xde, 0xad]),
  frame_bits(0x7ff, 8, list(range(1, 9))),
  frame_bits(0x1abcdef, 8, [0xff,0,0xff,0,0x55,0xaa,0x0f,0xf0], ext=True),
  frame_bits(0x456, 4, [], rtr=True),
  frame_bits(0, 0, []),
]
def w(target, name, data):
    d = os.path.join(out, target, 'testsuite'); os.makedirs(d, exist_ok=True)
    open(os.path.join(d, name), 'wb').write(data)
for tgt, cfg in (('can2040-rx', b'\x00\x04\x06'), ('can2040-rx-rp2350', b'\x02\x22\x24')):
    for i, f in enumerate(frames):
        w(tgt, 'frame%d' % i, cfg + b'\xf1' + rxops(words(list(f))) + b'\xd0\x00\x00\xd1\x00\x00\xf8')
    # ack injection sequence: frame, then TXPENDING/ACKDONE/MATCHED signals
    w(tgt, 'frame_ack', cfg + rxops(words(list(frames[0]))[:6]) + b'\xd3\x00\x01\xd0\x00\x00' + rxops(words(list(frames[0]))[6:]) + b'\xd1\x00\x00')
    # transmit then line idle / matched / maytx
    w(tgt, 'transmit', cfg + b'\xc0' + msg(0x123, 2, [1, 2]) + b'\xd2\x00\x02\xd1\x00\x00\xc0' + msg(0x80000123, 8, range(8)) + b'\xd3\x18\x00')
    # long idle: PIO "sync" counter overflow handling (data_state_line_passive)
    w(tgt, 'idle_overflow', cfg + b'\xf7' * 16 + rxops(words(list(frames[1]))) + b'\xf7' * 8)
    w(tgt, 'rx_stall', cfg + rxops(words(list(frames[0]))[:5]) + b'\xd2\x00\x80' + rxops(words(list(frames[0]))))
    w(tgt, 'monitor', cfg[:2] + b'\x00' + rxops(words(list(frames[2]))))
lb = 'can2040-loopback'
w(lb, 'std', b'\x00' + msg(0x123, 2, [0xde, 0xad]) + b'\x41\xff\xc1')
w(lb, 'ext', b'\x00' + msg(0x81abcdef, 8, range(8)) + b'\x41\xff\xc1\xc2')
w(lb, 'rtr', b'\x00' + msg(0x40000456, 4, []) + b'\x45\xff\xc2')
w(lb, 'queue', b'\x00' + msg(1, 1, [1]) + b'\x00' + msg(2, 2, [2, 2]) + b'\x00' + msg(3, 3, [3]*3) + b'\x41\xff\xc1\x41\xff\xc1\x41\xff\xc2')
w(lb, 'flip', b'\x00' + msg(0x55, 3, [9, 8, 7]) + b'\x41\x20\xc2\xc3\x41\xff\xc1')
w(lb, 'noack', b'\x00' + msg(0x66, 1, [1]) + b'\x40\xff\xc2\xc3\x41\xff\xc1')
w(lb, 'foreign', b'\x00' + msg(0x77, 1, [1]) + b'\x83\xff\x80\x00\xc2\xc3\x41\xff')
