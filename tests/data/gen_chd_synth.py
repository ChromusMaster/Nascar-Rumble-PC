# Builds tests/data/chd_synth.chd, the CHD fixture of tests/test_chd.c. It
# holds only synthetic data written by this script (no game data):
# track 1 MODE1/2352
# (16 sectors), track 2 AUDIO (10 sectors), track 3 AUDIO with a stored
# 4-sector pregap (INDEX 00) and 6 sectors after INDEX 01.
import struct
def gf2(v): return ((v << 1) ^ (0x11D if v & 0x80 else 0)) & 0xFF
def gfmul(a, b):
    r = 0
    while b:
        if b & 1: r ^= a
        a = gf2(a); b >>= 1
    return r
INV3 = 0xF4
def ecc_block(src, majc, minc, majm, mini, dst_off, buf):
    size = majc * minc
    for major in range(majc):
        idx = (major >> 1) * majm + (major & 1); a = b = 0
        for _ in range(minc):
            v = src[idx]; idx += mini
            if idx >= size: idx -= size
            a ^= v; b ^= v; a = gf2(a)
        a = gfmul(gf2(a) ^ b, INV3)
        buf[dst_off + major] = a; buf[dst_off + major + majc] = a ^ b
def edc(data):
    crc = 0
    for x in data:
        crc ^= x
        for _ in range(8): crc = (crc >> 1) ^ (0xD8018001 if crc & 1 else 0)
    return crc
def bcd(v): return ((v // 10) << 4) | (v % 10)
def data_sector(lba):
    s = bytearray(2352)
    s[0] = 0; s[1:11] = b'\xff' * 10; s[11] = 0
    a = lba + 150
    s[12] = bcd(a // 4500); s[13] = bcd((a // 75) % 60); s[14] = bcd(a % 75); s[15] = 1
    for i in range(2048): s[16 + i] = (lba * 7 + i * 13) & 0xFF
    struct.pack_into('<I', s, 2064, edc(s[0:2064]))
    buf = bytearray(s[12:])
    ecc_block(buf, 86, 24, 2, 86, 0x81C - 12, buf)
    ecc_block(buf, 52, 43, 86, 88, 0x8C8 - 12, buf)
    s[12:] = buf
    return bytes(s)
def audio_sector(k0):
    # random walk from a 32-bit LCG (restarted per sector): smooth but not
    # periodic, so FLAC compresses it better than deflate
    out = bytearray(); x = (k0 * 2654435761 + 1) & 0xFFFFFFFF; l = 0; r = 0
    for j in range(588):
        x = (x * 1103515245 + 12345) & 0xFFFFFFFF
        l += ((x >> 16) & 0x1F) - 16
        r -= ((x >> 8) & 0x1F) - 16
        l = max(-32768, min(32767, l)); r = max(-32768, min(32767, r))
        out += struct.pack('<hh', l, r)
    return bytes(out)
with open('synth.bin', 'wb') as f:
    for lba in range(16): f.write(data_sector(lba))
    for s in range(10 + 10): f.write(audio_sector(s * 588))
with open('synth.cue', 'w') as f:
    f.write('FILE "synth.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n'
            '  TRACK 02 AUDIO\n    INDEX 01 00:00:16\n'
            '  TRACK 03 AUDIO\n    INDEX 00 00:00:26\n    INDEX 01 00:00:30\n')

# Then, with chdman from MAME (not part of this repository):
#   chdman createcd -i synth.cue -o chd_synth.chd
# tests/test_chd.c regenerates the same sectors and compares them.
