#!/usr/bin/env python3
"""What a picture of a test game shows: red, green, light, dark or nothing. usage: tests/look.py PNG"""
import struct
import sys
import zlib

try:
    data = open(sys.argv[1], "rb").read()
except OSError:
    sys.exit(print("no picture"))
width, height, depth, kind = struct.unpack(">IIBB", data[16:26])
at, packed = 8, b""
while at < len(data):
    size, name = struct.unpack(">I4s", data[at:at + 8])
    if name == b"IDAT":
        packed += data[at + 8:at + 8 + size]
    at += size + 12
each = {2: 3, 6: 4}[kind]
line = width * each
rows, before = zlib.decompress(packed), bytes(line)
found = {"red": 0, "green": 0, "light": 0, "dark": 0, "black": 0}
for y in range(height * 3 // 5):
    how, row = rows[y * (line + 1)], bytearray(rows[y * (line + 1) + 1:(y + 1) * (line + 1)])
    for i in range(len(row)) if how else ():
        a, b, c = row[i - each] if i >= each else 0, before[i], before[i - each] if i >= each else 0
        p = a + b - c
        near = min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]
        row[i] = row[i] + [0, a, b, (a + b) // 2, near][how] & 255
    before = row
    if y > height // 2:
        for x in range(0, line, each):
            red, green, blue = row[x:x + 3]
            if max(red, green, blue) < 40: found["black"] += 1
            elif red > green + 60 and red > blue + 60: found["red"] += 1
            elif green > red + 60 and green > blue + 60: found["green"] += 1
            elif 130 < red < 200: found["light"] += 1
            elif 40 < red <= 130: found["dark"] += 1
every = sum(found.values())
print(next((name for name in ("red", "green", "light", "dark") if found[name] > every / 4), "nothing"))
