#!/usr/bin/env python3
"""Kleiner Linker: ein oder mehrere ARM-ELF-Objekte -> statisches Programm fuer den TomTom.
Aufruf: link.py ausgabe eingabe.o ...   (Apples clang bringt keinen ELF-Linker mit)"""
import struct, sys
BASE = 0x8000
out, objs, secs, glob = sys.argv[1], [], [], {}
for path in sys.argv[2:]:
    d = open(path, 'rb').read()
    assert d[:6] == b'\x7fELF\x01\x01', path
    shoff, = struct.unpack_from('<I', d, 32)
    n, = struct.unpack_from('<H', d, 48)
    objs.append((d, [list(struct.unpack_from('<10I', d, shoff + 40 * i)) for i in range(n)], {}))
# Reihenfolge: Code/Konstanten, Daten, BSS
def kind(s):
    if not s[2] & 2 or s[1] == 0x70000001: return None      # nicht geladen / .ARM.exidx
    return 2 if s[1] == 8 else 1 if s[2] & 1 else 0
pos, starts = BASE + 0x80, []                             # Platz fuer ELF- und Programmkopf
for k in range(3):
    if k == 1: pos = (pos + 0xFFF & ~0xFFF)
    pos = pos + 15 & ~15
    starts.append(pos)
    for d, sh, addr in objs:
        for i, s in enumerate(sh):
            if kind(s) == k and s[5]:
                a = max(s[8], 4); pos = pos + a - 1 & -a
                addr[i] = pos; secs.append((k, pos, d, s)); pos += s[5]
    if k == 1: data_end = pos
end = pos
img = bytearray(data_end - BASE)
for k, a, d, s in secs:
    if k < 2: img[a - BASE:a - BASE + s[5]] = d[s[4]:s[4] + s[5]]
def symbols(o):
    d, sh, addr = o
    st = next(s for s in sh if s[1] == 2); so = sh[st[6]][4]
    for i in range(st[5] // 16):
        nm, val, sz, info, oth, shn = struct.unpack_from('<IIIBBH', d, st[4] + 16 * i)
        name = d[so + nm:d.index(b'\0', so + nm)].decode()
        yield name, info >> 4, shn, (addr[shn] + val if shn in addr else val if shn == 0xFFF1 else None)
tabs = [list(symbols(o)) for o in objs]
for t in tabs:
    for name, bind, shn, v in t:
        if bind and shn and v is not None:
            assert name not in glob, 'doppelt: ' + name
            glob[name] = v
for (d, sh, addr), t in zip(objs, tabs):
    for s in sh:
        if s[1] == 4: raise SystemExit('RELA nicht unterstuetzt')
        if s[1] != 9 or s[7] not in addr: continue
        for i in range(s[5] // 8):
            off, info = struct.unpack_from('<II', d, s[4] + 8 * i)
            name, bind, shn, v = t[info >> 8]; ty = info & 255
            if ty == 40: continue                            # R_ARM_V4BX
            if v is None: v = glob.get(name)
            if v is None: raise SystemExit('fehlt: ' + name)
            p = addr[s[7]] + off; w, = struct.unpack_from('<I', img, p - BASE)
            if ty == 2: w = w + v & 0xFFFFFFFF               # ABS32
            elif ty == 3: w = w + v - p & 0xFFFFFFFF         # REL32
            elif ty in (1, 28, 29):                          # PC24, CALL, JUMP24
                a = (w & 0xFFFFFF ^ 0x800000) - 0x800000
                r = v - p + a * 4
                assert not r & 3 and -0x2000000 <= r < 0x2000000
                w = w & 0xFF000000 | r >> 2 & 0xFFFFFF
            else: raise SystemExit('Relokation %d (%s)' % (ty, name))
            struct.pack_into('<I', img, p - BASE, w)
rw = starts[1]
img = img.ljust(rw - BASE, b'\0')
img[:52] = b'\x7fELF\x01\x01\x01' + bytes(9) + struct.pack('<HHIIIIIHHHHHH', 2, 40, 1, glob['_start'], 52, 0, 2, 52, 32, 2, 0, 0, 0)
img[52:84] = struct.pack('<8I', 1, 0, BASE, BASE, rw - BASE, rw - BASE, 5, 0x1000)
img[84:116] = struct.pack('<8I', 1, rw - BASE, rw, rw, data_end - rw, end - rw, 6, 0x1000)
open(out, 'wb').write(img)
print('%s: %d Bytes, Start 0x%x, Speicherende 0x%x' % (out, len(img), glob['_start'], end))
