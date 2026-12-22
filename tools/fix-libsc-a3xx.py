#!/usr/bin/env python3
#
# Copyright (C) 2026 The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#
"""Repairs program binary loading in the Adreno 3xx shader compiler library.

libsc-a3xx.so of the V@140.0 driver (compiler E031.29.00.00) refuses most of the program binaries it
wrote itself ("Invalid binary image passed to glProgramBinaryOES"). amd_build_program_binary() stores
one table entry per texture and shader stage, but only one name record for neighbouring entries with
the same name. amd_load_program_binary() reads one name record per entry, runs into the next table
and gives up. Programs that use a texture in the fragment shader are affected, which is nearly all of
them, so the driver's shader cache (EGL_ANDROID_blob_cache) never worked for them and every app
compiled its shaders again at each start: 20 to 400 ms each, seconds for Firefox's SVG filter shader.

The repair: before the loader reads the name records, a small routine in the unused bytes behind the
code counts the unique names with the writer's own rule (neighbouring entries, os_strcmp()), and the
loop stops at that number. Binaries written before the repair stay valid.

Usage: fix-libsc-a3xx.py <library>      changes the file in place; does nothing if already repaired
"""

import hashlib
import struct
import sys

ORIGINAL_SHA1 = "231201bcfead5f930537d2fba22d89b00e673386"
REPAIRED_SHA1 = "a6905c35cc0cfe1259b8b5605cdf96bc30fd95fe"

CODE_VADDR = 0x28000   # address of the code segment, which starts at file offset 0
ROUTINE = 0x47EC20     # address of the new routine, behind the code
LOOP_SETUP = 0xCE5B4   # add.w r11, sp, #0x70
LOOP_TEST = 0xCE5BC    # ldr r2, [r4, #0x18] ; cmp r5, r2
OS_STRCMP = 0x37D94    # os_strcmp() PLT entry (ARM code)


def branch(src, dst, arm):
    """Encodes a Thumb BL, or a BLX to ARM code.

    @param src address of the instruction
    @param dst address to call
    @param arm True if dst is ARM code
    @return the 4 bytes of the instruction
    """
    off = dst - ((src + 4) & ~3 if arm else src + 4)
    s = off >> 31 & 1
    j1 = (1 ^ (off >> 23 & 1)) ^ s
    j2 = (1 ^ (off >> 22 & 1)) ^ s
    first = 0xF000 | s << 10 | (off >> 12 & 0x3FF)
    if arm:
        return struct.pack("<HH", first, 0xC000 | j1 << 13 | j2 << 11 | (off >> 2 & 0x3FF) << 1)
    return struct.pack("<HH", first, 0xD000 | j1 << 13 | j2 << 11 | (off >> 1 & 0x7FF))


def routine():
    """Assembles the counting routine.

    On entry r4 is the program object: [r4, #0x10] points to the texture entries (0x24 bytes each, the
    name first), [r4, #0x18] is their number. On return r8 is the number of unique names and r11 is
    sp + 0x70, as set by the instruction the call replaces. r5 to r7 are kept.

    @return the machine code
    """
    loop, skip, done = ROUTINE + 16, ROUTINE + 36, ROUTINE + 40
    code = b""

    def put(*halfwords):
        """Appends instructions.

        @param halfwords 16-bit values
        @return None
        """
        nonlocal code
        code += struct.pack(f"<{len(halfwords)}H", *halfwords)

    def distance(label):
        """Branch distance from the next instruction to a label.

        @param label address
        @return distance in halfwords
        """
        return (label - (ROUTINE + len(code)) - 4) >> 1

    put(0xF10D, 0x0B70)                                 # add.w  r11, sp, #0x70
    put(0xB5E0)                                         # push   {r5, r6, r7, lr}
    put(0x69A5)                                         # ldr    r5, [r4, #0x18]
    put(0x46A8)                                         # mov    r8, r5
    put(0x6926)                                         # ldr    r6, [r4, #0x10]
    put(0x3D01)                                         # subs   r5, #1
    put(0xDD00 | distance(done) & 0xFF)                 # ble    done
    assert ROUTINE + len(code) == loop
    put(0x6830)                                         # ldr    r0, [r6]
    put(0xF856, 0x1F24)                                 # ldr    r1, [r6, #0x24]!
    put(0xB100 | distance(skip) << 3)                   # cbz    r0, skip
    put(0xB101 | distance(skip) << 3)                   # cbz    r1, skip
    code += branch(ROUTINE + len(code), OS_STRCMP, True)  # blx  os_strcmp
    put(0xB900 | distance(skip) << 3)                   # cbnz   r0, skip
    put(0xF1A8, 0x0801)                                 # sub.w  r8, r8, #1
    assert ROUTINE + len(code) == skip
    put(0x3D01)                                         # subs   r5, #1
    put(0xDC00 | distance(loop) & 0xFF)                 # bgt    loop
    assert ROUTINE + len(code) == done
    put(0xBDE0)                                         # pop    {r5, r6, r7, pc}
    return code


def repair(data):
    """Repairs the library.

    @param data contents of the original library
    @return contents of the repaired one
    """
    data = bytearray(data)

    def replace(address, old, new):
        """Replaces code after checking what is there.

        @param address address of the first byte
        @param old expected bytes
        @param new new bytes, as many as old
        @return None
        """
        at = address - CODE_VADDR
        assert len(old) == len(new) and data[at:at + len(old)] == old, hex(address)
        data[at:at + len(old)] = new

    code = routine()
    replace(LOOP_SETUP, bytes.fromhex("0df1700b"), branch(LOOP_SETUP, ROUTINE, False))
    replace(LOOP_TEST, bytes.fromhex("a2699542"), struct.pack("<HH", 0x4545, 0xBF00))  # cmp r5, r8
    replace(ROUTINE, bytes(len(code)), code)

    # The code segment now ends behind the routine (still within its last page).
    header, = struct.unpack_from("<I", data, 28)
    while struct.unpack_from("<I", data, header)[0] != 1:  # PT_LOAD
        header += 32
    end = ROUTINE - CODE_VADDR + len(code)
    old_end, = struct.unpack_from("<I", data, header + 16)
    assert old_end <= end <= (old_end + 4095 & ~4095)
    struct.pack_into("<2I", data, header + 16, end, end)
    return bytes(data)


def main():
    """Repairs the file given on the command line.

    @return None; ends with an error message if it is not the expected library
    """
    if len(sys.argv) != 2:
        sys.exit("usage: fix-libsc-a3xx.py <library>")
    with open(sys.argv[1], "rb") as f:
        data = f.read()
    sha1 = hashlib.sha1(data).hexdigest()
    if sha1 == REPAIRED_SHA1:
        return
    if sha1 != ORIGINAL_SHA1:
        sys.exit(f"{sys.argv[1]}: unknown version ({sha1})")
    data = repair(data)
    if hashlib.sha1(data).hexdigest() != REPAIRED_SHA1:
        sys.exit(f"{sys.argv[1]}: unexpected result")
    with open(sys.argv[1], "wb") as f:
        f.write(data)


main()
