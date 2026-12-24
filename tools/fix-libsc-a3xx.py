#!/usr/bin/env python3
#
# Copyright (C) 2026 The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#
"""Repairs two bugs in the Adreno 3xx shader compiler library, libsc-a3xx.so of the V@140.0 driver
(compiler E031.29.00.00).

1. It refuses most of the program binaries it wrote itself ("Invalid binary image passed to
glProgramBinaryOES"). amd_build_program_binary() stores one table entry per texture and shader stage,
but only one name record for neighbouring entries with the same name. amd_load_program_binary() reads
one name record per entry, runs into the next table and gives up. Programs that use a texture in the
fragment shader are affected, which is nearly all of them, so the driver's shader cache
(EGL_ANDROID_blob_cache) never worked for them and every app compiled its shaders again at each start:
20 to 400 ms each, seconds for Firefox's SVG filter shader.

The repair: before the loader reads the name records, a small routine in the unused bytes behind the
code counts the unique names with the writer's own rule (neighbouring entries, os_strcmp()), and the
loop stops at that number. Binaries written before the repair stay valid.

2. It never finishes linking some shaders. A function that walks through a shader's intermediate code
goes back to the start of its loop without moving on when it meets an instruction that it doesn't
know. pow() with an exponent straight from a uniform block leaves such a word behind, so every app
made with a recent Flutter hung at its first text.

The repair: it moves on by one word, like for instructions without operands. Linking such a shader
then ends with an error. (libGLESv2 rewrites the shaders that are known to need this.)

Usage: fix-libsc-a3xx.py <library>      changes the file in place; does nothing if already repaired
"""

import hashlib
import struct
import sys

ORIGINAL_SHA1 = "231201bcfead5f930537d2fba22d89b00e673386"
BINARIES_SHA1 = "a6905c35cc0cfe1259b8b5605cdf96bc30fd95fe"  # only the first repair
REPAIRED_SHA1 = "07340805b355f8a4502e0b6b9422d3fd6b098803"

CODE_VADDR = 0x28000   # address of the code segment, which starts at file offset 0
ROUTINE = 0x47EC20     # address of the new routine, behind the code
LOOP_SETUP = 0xCE5B4   # add.w r11, sp, #0x70
LOOP_TEST = 0xCE5BC    # ldr r2, [r4, #0x18] ; cmp r5, r2
OS_STRCMP = 0x37D94    # os_strcmp() PLT entry (ARM code)
UNKNOWN_CODE = 0x1106A0  # beq.w taken for an unknown instruction
LOOP_START = 0x11015A    # where it went: the next round, with the same instruction
NEXT_WORD = 0x11057E     # where it goes now: adds r1, #4, then the next round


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


def branch_if_equal(src, dst):
    """Encodes a Thumb-2 BEQ.W.

    @param src address of the instruction
    @param dst address to go to
    @return the 4 bytes of the instruction
    """
    off = dst - (src + 4)
    first = 0xF000 | (off >> 31 & 1) << 10 | (off >> 12 & 0x3F)
    second = 0x8000 | (off >> 18 & 1) << 13 | (off >> 19 & 1) << 11 | (off >> 1 & 0x7FF)
    return struct.pack("<HH", first, second)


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


def repair_endless_loop(data):
    """Makes the compiler move on at unknown instructions.

    @param data contents of the library
    @return contents of the repaired one
    """
    data = bytearray(data)
    at = UNKNOWN_CODE - CODE_VADDR
    assert data[at:at + 4] == branch_if_equal(UNKNOWN_CODE, LOOP_START)
    assert data[NEXT_WORD - CODE_VADDR:][:2] == bytes.fromhex("0431")  # adds r1, #4
    data[at:at + 4] = branch_if_equal(UNKNOWN_CODE, NEXT_WORD)
    return bytes(data)


def repair_binaries(data):
    """Makes the loader of program binaries read as many names as there are.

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
    if sha1 not in (ORIGINAL_SHA1, BINARIES_SHA1):
        sys.exit(f"{sys.argv[1]}: unknown version ({sha1})")
    if sha1 == ORIGINAL_SHA1:
        data = repair_binaries(data)
    data = repair_endless_loop(data)
    if hashlib.sha1(data).hexdigest() != REPAIRED_SHA1:
        sys.exit(f"{sys.argv[1]}: unexpected result")
    with open(sys.argv[1], "wb") as f:
        f.write(data)


main()
