"""Writes three tiny made-up "games" (no real game data) for the automated test."""
import pathlib
import struct
import sys

out = pathlib.Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)


def put(buffer, offset, fmt, *values):
    struct.pack_into(">" + fmt, buffer, offset, *values)


dol = bytearray(0x200)
put(dol, 0x00, "I", 0x100)
put(dol, 0x48, "I", 0x80003100)
put(dol, 0x90, "I", 0x100)
put(dol, 0xE0, "I", 0x80003100)
(out / "test.dol").write_bytes(dol)

gc = bytearray(4 * 1024 * 1024)
gc[0:6] = b"GRLE01"
put(gc, 0x1C, "I", 0xC2339F3D)
gc[0x20:0x2A] = b"RELAY TEST"
put(gc, 0x420, "IIII", 0x2540, 0x3000, 12, 12)
gc[0x3000] = 1
put(gc, 0x3008, "I", 1)
gc[0x2540:0x2740] = dol
(out / "test-gc.iso").write_bytes(gc)

wii = bytearray(0x80000)
wii[0:6] = b"RZZP01"
put(wii, 0x18, "I", 0x5D1C9EA3)
wii[0x20:0x2A] = b"RELAY WII!"
wii[0x60] = wii[0x61] = 1  # no hashes, no encryption
put(wii, 0x40000, "II", 1, 0x40020 >> 2)
put(wii, 0x40020, "II", 0x50000 >> 2, 0)
partition, title_id = 0x50000, 0x00010000525A5A50
put(wii, partition, "I", 0x00010001)
put(wii, partition + 0x1DC, "Q", title_id)
put(wii, partition + 0x2A4, "II", 0x208, 0x2C0 >> 2)
put(wii, partition + 0x2B8, "I", 0x10000 >> 2)
tmd = partition + 0x2C0
put(wii, tmd, "I", 0x00010001)
put(wii, tmd + 0x18C, "Q", title_id)
put(wii, tmd + 0x19C, "H", 2)
data = partition + 0x10000
wii[data:data + 6] = b"RZZP01"
put(wii, data + 0x18, "I", 0x5D1C9EA3)
put(wii, data + 0x420, "IIII", 0x2500 >> 2, 0x3000 >> 2, 12 >> 2, 12 >> 2)
wii[data + 0x2500:data + 0x2700] = dol
wii[data + 0x3000] = 1
put(wii, data + 0x3008, "I", 1)
(out / "test-wii.iso").write_bytes(wii)
