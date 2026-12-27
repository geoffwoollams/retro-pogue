#!/usr/bin/env python3
"""Small games for the tests, one for each console, made from their processors' own instructions.
usage: tests/games.py FOLDER

All do the same: stripes move by a pixel each frame, red ones, and green ones from when a button was pressed (A, on the Mega Drive
X), which the battery keeps. The Game Boy ones send it through the cable, too. The Nintendo 64 one only has the red ones.
All but that and the SNES one sound a tone."""
import os, struct, sys, zipfile, zlib

out = sys.argv[1]
os.makedirs(os.path.join(out, "odd"), exist_ok=True)


def code(text):
    """Hexadecimal, with what comes after ; left out"""
    return bytes.fromhex("".join(line.split(";")[0] for line in text.splitlines()))


def put(name, data):
    with open(os.path.join(out, name), "wb") as file:
        file.write(data)
    return data


def placed(size, parts, fill=0):
    data = bytearray([fill]) * size
    for at, part in parts.items():
        data[at:at + len(part)] = part
    return data


# ---- Game Boy
def game_boy(name, color):
    start = code("""
        F3 31 FE DF         ; di, ld sp
        3E 0A EA 00 00      ; the battery's memory on
        F0 44 FE 90 20 FA   ; wait for line 144
        AF E0 40            ; screen off
        21 00 80 0E 08      ; ld hl,8000  ld c,8
        3E F0 22 3E 00 22 0D 20 F7  ; tile 0: half of it colour 1
        21 00 98 01 00 04   ; the map
        AF 22 0B 78 B1 20 F9
        3E 91 E0 40
        AF EA 00 C0
        3E 80 E0 26 3E 77 E0 24 3E FF E0 25 ; a tone
        3E 80 E0 11 3E F0 E0 12 AF E0 13 3E 87 E0 14
    """)
    frame = code("""
        F0 44 FE 90 20 FA   ; wait for line 144
        21 00 C0 34 7E E0 43    ; counter, and scrolling by it
        3E 10 E0 00 F0 00 F0 00 F0 00 ; the buttons
        E6 01 20 0F         ; A isn't held: go on
        3E 42 EA 00 A0      ; it is: kept, and sent through the cable
        E0 01 3E 81 E0 02
        18 16 00 00
        F0 02 E6 80 20 10   ; still waiting for the other one
        F0 01 FE 42 20 03 EA 00 A0  ; what it sent is kept here, too
        AF E0 01 3E 80 E0 02
        FA 00 A0 FE 42      ; what is kept
        0E 04 20 02 0E 08   ; colours by it: 1 light, or darker
        79 E0 47
        3E 80 E0 68 AF E0 69 E0 69 ; the same for the colour one: 0 black
        FA 00 A0 FE 42 01 1F 00 20 03 01 E0 03
        79 E0 69 78 E0 69
        F0 44 FE 91 20 FA   ; line 145
        C3                  ; again
    """) + struct.pack("<H", 0x150 + len(start))
    rom = placed(0x8000, {
        0x100: code("00 C3 50 01"), 0x134: b"TEST GAME", 0x143: bytes([color]), 0x147: b"\x03\x00\x02", 0x150: start + frame})
    total = 0
    for byte in rom[0x134:0x14D]:
        total = (total - byte - 1) & 255
    rom[0x14D] = total
    return put(name, rom)


gb = game_boy("Test Game (Europe).gb", 0)
gbc = game_boy("Test Game (USA).gbc", 0x80)


# ---- Game Boy Advance
def arm(*words):
    return struct.pack("<%dI" % len(words), *words)


gba = placed(0x8000, {
    0: arm(0xEA00002E), 0xA0: b"TEST GAME", 0xAC: b"ATGE00", 0xB2: b"\x96", 0x400: b"SRAM_V113\0\0\0",
    0xC0: arm(
        0xE3A00404,  # mov r0,#0x04000000
        0xE3A01C01,  # mov r1,#0x100: mode 0, background 0
        0xE1C010B0,  # strh r1,[r0]
        0xE3A01C01,  # its map from 0x06000800
        0xE1C010B8,  # strh r1,[r0,#8]
        0xE3A02406,  # mov r2,#0x06000000
        0xE59F109C,  # ldr r1,=0x00001111
        0xE3A03008,  # mov r3,#8
        0xE4821004,  # str r1,[r2],#4: tile 0
        0xE2533001, 0x1AFFFFFC,
        0xE3A04000,  # mov r4,#0
        0xE3A0540E,  # mov r5,#0x0E000000: the battery's memory
        0xE3A06405,  # mov r6,#0x05000000: colours
        0xE3A01C42, 0xE1C018B8, 0xE3A01080, 0xE1C018B4, 0xE3A01C11, 0xE3811077, 0xE1C018B0, 0xE3A01002, 0xE1C018B2,  # a tone
        0xE3A01A0F, 0xE3811080, 0xE1C016B2, 0xE3A01C84, 0xE1C016B4,
        # frame:
        0xE1D020B6, 0xE35200A0, 0x1AFFFFFC,  # wait for line 160
        0xE2844001,  # add r4,r4,#1
        0xE1C041B0,  # strh r4,[r0,#0x10]: scrolling
        0xE2801C01, 0xE1D123B0,  # ldrh r2,[r0 + 0x130]: buttons
        0xE3120001,  # tst r2,#1
        0x03A02042, 0x05C52000,  # held: 0x42 to the battery
        0xE5D52000, 0xE3520042,
        0x13A0101F, 0x03A01E3E,  # red, or green
        0xE1C610B2,  # strh r1,[r6,#2]
        0xE1D020B6, 0xE35200A1, 0x1AFFFFFC,  # line 161
        0xEAFFFFEC,
        0x00001111)})
gba[0xBD] = -(0x19 + sum(gba[0xA0:0xBD])) & 255
put("Test Game (Europe).gba", gba)
# three that want a cable, each another game
trio = bytearray(gba[:0xC4]) + arm(
    0xE2802C01,  # add r2,r0,#0x100
    0xE3A01000, 0xE1C213B4,  # strh #0,[r2,#0x34]: the port is for a cable
    0xE3A01A06, 0xE3811003, 0xE1C212B8,  # strh #0x6003,[r2,#0x28]: with others, and an interrupt
    0xE2802C02, 0xE3A01080, 0xE1C210B0) + gba[0xC4:-36]  # strh #0x80,[r2 + 0x100]
os.makedirs(os.path.join(out, "odd/trio"), exist_ok=True)
for number in range(1, 4):
    put("odd/trio/%d.gba" % number, trio[:-1] + bytes([number]))

# ---- NES: no mapper, 32 KB, a battery
nes = b"NES\x1A\x02\x01\x02\x00" + bytes(8) + placed(0x8000, {
    0: code("""
        78 D8 A2 FF 9A          ; sei cld, the stack
        2C 02 20 10 FB 2C 02 20 10 FB ; two times the end of a picture
        A9 00 85 00 8D 00 20 A9 0A 8D 01 20
        A9 01 8D 15 40 A9 BF 8D 00 40 A9 08 8D 01 40 A9 FD 8D 02 40 A9 00 8D 03 40 ; a tone
        ; frame (8034):
        2C 02 20 10 FB
        E6 00
        A9 01 8D 16 40 A9 00 8D 16 40 AD 16 40 29 01 ; A
        F0 05 A9 42 8D 00 60
        A9 3F 8D 06 20 A9 00 8D 06 20 A9 0F 8D 07 20 ; colours: 0 black
        A2 16 AD 00 60 C9 42 D0 02 A2 2A 8E 07 20   ; 1 red, or green
        A9 00 8D 06 20 8D 06 20 A5 00 8D 05 20 A9 00 8D 05 20
        4C 34 80
    """), 0x7FFA: b"\x00\x80\x00\x80\x00\x80"}) + placed(0x2000, {0: b"\xF0" * 8})
put("Test Game (Europe).nes", nes)
# 2 GB of program and as much of pictures, by its header: together that is 0 in 32 bits
put("odd/sizes.nes", b"NES\x1A\x7C\x7C\x00\x08\x00\xFF" + nes[10:])

# ---- SNES: LoROM, 8 KB with a battery
snes = placed(0x8000, {
    0: code("""
        78 18 FB C2 10 E2 20    ; its own mode, with short numbers in A and long ones in X
        A2 FF 1F 9A
        A9 8F 8D 00 21          ; dark
        9C 05 21                ; mode 0
        A9 04 8D 07 21 9C 0B 21 ; background 1: map at 0400, tiles at 0
        A9 80 8D 15 21
        A2 00 00 8E 16 21 A0 08 00
        A2 F0 00 8E 18 21 88 D0 FA ; tile 0
        A2 00 04 8E 16 21 A0 00 04
        A2 00 00 8E 18 21 88 D0 FA ; the map
        A9 01 8D 2C 21 A9 01 8D 00 42 9C 0E 21 9C 0E 21
        A9 0F 8D 00 21 C2 20 64 10 E2 20
        ; frame (8053):
        AD 12 42 30 FB AD 12 42 10 FB   ; until the picture has ended
        E6 10 A5 10 8D 0D 21 9C 0D 21
        AD 12 42 4A B0 FA               ; until the controllers were read
        AD 18 42 29 80 F0 06 A9 42 8F 00 00 70  ; A
        9C 21 21 9C 22 21 9C 22 21
        AF 00 00 70 C9 42 F0 0A
        A9 1F 8D 22 21 9C 22 21 80 0A
        A9 E0 8D 22 21 A9 03 8D 22 21
        4C 53 80
    """), 0x7FC0: b"TEST GAME            " + bytes([0x20, 0x02, 0x08, 0x03, 0x02, 0x33, 0]),
    0x7FFC: b"\x00\x80"})
snes[0x7FDC:0x7FE0] = b"\xFF\xFF\x00\x00"
total = sum(snes) & 0xFFFF
snes[0x7FDC:0x7FE0] = struct.pack("<HH", total ^ 0xFFFF, total)
put("Test Game (Europe).sfc", snes)
put("odd/copied.smc", bytes(512) + snes)

# ---- Master System
sms = placed(0x10000, {
    0: code("""
        F3 ED 56 31 F0 DF       ; di, im 1, the stack
        21 C0 00 0E BF 06 12 ED B3  ; the screen, still off: its registers, from 00C0
        3E 00 D3 BF 3E 40 D3 BF ; tile 0
        06 08 3E F0 D3 BE AF D3 BE D3 BE D3 BE 10 F3
        3E 00 D3 BF 3E 78 D3 BF ; the map
        01 00 07 AF D3 BE 0B 78 B1 20 F8
        3E E0 D3 BF 3E 81 D3 BF ; on
        3E 08 32 FC FF          ; the battery's memory at 8000
        AF 32 00 C0
        3E 8E D3 7F 3E 0F D3 7F 3E 90 D3 7F ; a tone
        DB BF
        ; frame:
        DB BF 07 30 FB          ; until the picture has ended
        21 00 C0 34 7E D3 BF 3E 88 D3 BF ; scrolling
        DB DC E6 10 20 05 3E 42 32 00 80 ; button 1
        AF D3 BF 3E C0 D3 BF AF D3 BE
        3A 00 80 FE 42 3E 03 20 02 3E 0C D3 BE
        18 CC
    """), 0xC0: code("06 80 A0 81 FF 82 FF 85 FF 86 FF 87 00 88 00 89 FF 8A"),
    0x7FF0: b"TMR SEGA" + bytes(7) + b"\x4E"})
put("Test Game (Europe).sms", sms)

# ---- Mega Drive. It asks the controller with six buttons twice for one answer, with the end of a frame between
mega = placed(0x8000, {
    0: struct.pack(">II", 0xFFFE00, 0x200),
    0x100: b"SEGA MEGA DRIVE (C)TEST 2026.JAN" + b"TEST GAME".ljust(48) + b"TEST GAME".ljust(48) + b"GM 00000000-00",
    0x190: b"J6".ljust(16) + struct.pack(">IIII", 0, 0x7FFF, 0xFF0000, 0xFFFFFF) + b"RA\xF8\x20" + struct.pack(">II", 0x200001, 0x203FFF),
    0x1F0: b"JUE".ljust(16),
    0x200: code("""
        46FC2700 41F900C00004 43F900C00000 45F900A10003
        30BC8004 30BC8144 30BC8230 30BC8407 30BC8700 30BC8B00 30BC8C81 30BC8D3F 30BC8F02 30BC9001
        20BC40000000 7007 22BC11110000 51C8FFF8 ; tile 0
        20BC40000003 303C0FFF 32BC0000 51C8FFFA ; the maps
        20BC60000003 303C07FF 32BC0000 51C8FFFA
        13FC004000A10009 13FC004000A10003 7E00
        13FC000100A130F1                ; the battery's memory
        13FC008E00C00011 13FC000F00C00011 13FC009000C00011 ; a tone
        ; frame:
        3010 08000003 66F8 3010 08000003 67F8 ; until the picture has ended
        5247 20BC7C000003 3287 3287     ; scrolling
        14BC0000 4E714E71 14BC0040 4E714E71 14BC0000 4E714E71 14BC0040 4E714E71 14BC0000
        303C0258 51C8FFFE               ; some lines later
        14BC0040 4E714E71 1212
        08010002 6608 13FC004200200001  ; X
        20BCC0020000 143900200001 0C020042
        6606 32BC00E0 6004 32BC000E
        6082
    """)})
put("Test Game (Europe).md", mega)

# ---- Nintendo 64: all of it is in the cartridge's first program, which runs from the signal processor's memory
def mips(*words):
    return struct.pack(">%dI" % len(words), *words)


screen = (
    0x3C08A440,  # lui t0,0xA440: the screen
    0x3C09A010,  # lui t1,0xA010: the picture
    0x3C0AA440,
    0x240B3202, 0xAD0B0000,  # 16 bits a pixel
    0x3C0B0010, 0xAD0B0004, 0x240B0140, 0xAD0B0008, 0x240B0002, 0xAD0B000C,
    0x3C0B0404, 0x356B233A, 0xAD0B0014, 0x240B0271, 0xAD0B0018,
    0x3C0B0015, 0x356B0C69, 0xAD0B001C, 0x3C0B0C6F, 0x356B0C6E, 0xAD0B0020,
    0x3C0B0080, 0x356B0300, 0xAD0B0024, 0x3C0B005F, 0x356B0239, 0xAD0B0028,
    0x3C0B0009, 0x356B026B, 0xAD0B002C, 0x240B0200, 0xAD0B0030, 0x240B0400, 0xAD0B0034)
n64 = placed(0x101000, {
    0: struct.pack(">IIII", 0x80371240, 0xF, 0x80000400, 0), 0x20: b"TEST GAME".ljust(20), 0x3B: b"NTGP",
    0x40: mips(
        *screen,
        0x240C0000,  # t4: the counter
        # frame:
        0x8D0B0010, 0x2D6D0200, 0x15A0FFFD, 0x00000000,  # until line 512
        0x258C0001,
        0x3C0EF801, 0x35CEF801,  # t6: red
        0x01207821, 0x240B0000,  # t7: where, t3: across
        # pixels:
        0x016C6821, 0x31AD0008, 0x51A00001, 0x01C06821, 0x00000000,
        0xADED0000, 0x25EF0004, 0x256B0002,
        0x3C0DA012, 0x35AD5800, 0x15EDFFF5, 0x00000000,
        0x8D0B0010, 0x2D6D0200, 0x11A0FFFD, 0x00000000,
        0x1000FFE8, 0x00000000)})
put("Test Game (Europe).z64", n64)

# One with a program of 2 MB, which it writes itself: 65536 pieces, each of which goes on to the next. Compiled, they are far more than
# that. Around them it calls a loop from its start, and then from its middle, and adds up how long that took: a console that had to
# forget what it compiled in between, and does it in another way, takes another time
long_way = mips(
    # 0x80080000, the loop: t2 times
    0x240A0002, 0x00000000,
    0x254AFFFF, 0x1D40FFFE, 0x00000000,  # its middle, 0x80080008
    0x03E00008, 0x00000000, 0x00000000,
    # 0x80080020, for ever; s0 is where it keeps what it finds
    0x3C108009,
    0x0C020000, 0x00000000, 0x0C040000, 0x00000000,  # the loop, and all the pieces
    0x40114800, 0x0C020002, 0x240A0001, 0x40124800,  # the loop's middle, once, and the time before and after
    0x02519023, 0x8E0B0008, 0x01725821, 0xAE0B0008,
    0x8E0B000C, 0x256B0001, 0xAE0B000C,
    0x08020009, 0x00000000,
    # 0x80080068, a piece
    0x8E090000, 0x01094021, 0xAE080004, 0x96090006, 0x01094026, 0xA6080002, 0x08040008, 0x25080001)
start = len(screen) + 34
put("Long Game (Europe).z64", placed(0x101000, {
    0: struct.pack(">IIII", 0x80371240, 0xF, 0x80000400, 0), 0x20: b"LONG GAME".ljust(20), 0x3B: b"NLGP",
    0x40: mips(
        *screen,
        0x3C08A400, 0x35080040 + 4 * start, 0x3C09A008, 0x240A0000 + len(long_way) // 4,  # t0 to t1, t2 words
        0x8D0B0000, 0xAD2B0000, 0x25080004, 0x254AFFFF, 0x1D40FFFB, 0x25290004,
        0x3C09A010, 0x3C0A0001, 0x3C0CA008, 0x8D8E0080,  # t1: the pieces, t2: so many, t6: the jump to the next
        0x240F0008,  # each piece: t7 words of it
        0x258D0068, 0x8DAB0000, 0xAD2B0000, 0x25AD0004, 0x25EFFFFF, 0x1DE0FFFB, 0x25290004,
        0xAD2EFFF8, 0x25CE0008, 0x254AFFFF, 0x1D40FFF4, 0x00000000,
        0x3C0B03E0, 0x356B0008, 0xAD2BFFF8,  # the last one goes back
        0x3C088008, 0x35080020, 0x01000008, 0x00000000) + long_way}))
put("odd/swapped.v64", b"".join(bytes([n64[i + 1], n64[i]]) for i in range(0, len(n64), 2)))
put("odd/little.n64", b"".join(n64[i:i + 4][::-1] for i in range(0, len(n64), 4)))

# ---- what isn't a game, or not a whole one
put("odd/empty.gb", b"")
put("odd/zeros.nes", bytes(40976))
put("odd/noise.sfc", bytes((i * 7919 >> 3) & 255 for i in range(65536)))
put("odd/noise.bin", bytes((i * 104729 >> 5) & 255 for i in range(65536)))
put("odd/text.gba", b"These are only words. " * 400)
put("odd/noise.zip", b"PK\3\4" + bytes(range(256)) * 8)
with zipfile.ZipFile(os.path.join(out, "Packed Game (Europe).zip"), "w", zipfile.ZIP_DEFLATED) as pack:
    pack.writestr("read me.txt", "Not this one.")
    pack.writestr("folder/Packed Game (Europe).nes", nes)
with zipfile.ZipFile(os.path.join(out, "odd/two.zip"), "w") as pack:
    pack.writestr("One.nes", nes)
    pack.writestr("Two.gb", bytes(gb))


# a .7z with one file in it, stored
def seven_zip(name, file):
    size = b"\xC0" + struct.pack("<H", len(file))
    name = name and (name + "\0").encode("utf-16-le")
    names = b"\x11" + bytes([len(name) + 1]) + b"\0" + name if name else b""
    about = b"\x01\x04\x06\x00\x01\x09" + size + b"\x00\x07\x0B\x01\x00\x01\x01\x00\x0C" + size + b"\x00\x00\x05\x01" + names + b"\x00\x00"
    start = struct.pack("<QQI", len(file), len(about), zlib.crc32(about))
    return b"7z\xBC\xAF\x27\x1C\x00\x04" + struct.pack("<I", zlib.crc32(start)) + start + file + about


put("Other Game (Europe).7z", seven_zip("Other Game (Europe).nes", nes))
put("odd/nameless.7z", seven_zip(None, nes))
with zipfile.ZipFile(os.path.join(out, "odd/none.zip"), "w") as pack:
    pack.writestr("read me.txt", "Nothing here.")
