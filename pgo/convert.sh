#!/bin/bash
#
# Copyright (C) 2026 The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#
# Makes the speed profiles in this folder again, from Google's 64 bit ones in toolchain/pgo-profiles. Needed when that
# repository gets new profiles or a library changes a lot; an old profile does no harm, it just helps less.
#
# Usage: build the ROM once, then: device/samsung/msm8974-common/pgo/convert.sh [library...]
#   library   only these; without any, all that have a file here
# Prints for each library how many of the profile's samples belong to functions that exist here, before and after.

set -e
HERE=$(dirname "$(readlink -f "$0")")
TOP=${HERE%/device/samsung/msm8974-common/pgo}
OUT=${OUT_DIR:-$TOP/out}
GOOGLE=$TOP/toolchain/pgo-profiles/sampling
LLVM=$(ls -d "$TOP"/prebuilts/clang/host/linux-x86/clang-r*/bin | tail -1)
NEWEST=$(ls -d "$GOOGLE"/*-next | tail -1)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

# Brief: finds Google's profile of a library.
# Params: $1 library
# Prints: the path, nothing if there is none
google_profile() {
    local f
    for f in "$NEWEST/$1.afdo" "$NEWEST/$1_arm64.afdo" "$GOOGLE/$1_arm64.afdo"; do
        [ -f "$f" ] && echo "$f" && return
    done
    return 0
}

# Brief: collects the names of all functions of a library's 32 bit build: from the object files, which still have the
#        functions that are inlined later, and from the finished library.
# Params: $1 library
# Prints: one name per line
our_names() {
    {
        grep -E "_afdo-$1(_|\$)" "$WORK/dirs" | while read -r d; do find "$d" -name '*.o'; done |
            xargs -r -n 60 "$LLVM/llvm-nm" --defined-only -j 2>/dev/null
        find "$OUT"/target/product/*/symbols -type f \( -name "$1.so" -o -name "$1" \) | head -3 |
            xargs -r -n 1 "$LLVM/llvm-nm" --defined-only -j 2>/dev/null | sed 's/^__dl_//'
    } | grep -vE ':$|^\$|^\.L|^$|\.cfi$|\.llvm\.' | sort -u
}

find "$OUT/soong/.intermediates" -maxdepth 9 -type d -name 'android_arm_*_afdo-*' -prune > "$WORK/dirs"
for lib in ${*:-$(ls "$HERE"/*.afdo | xargs -n 1 basename -s .afdo)}; do
    from=$(google_profile "$lib")
    [ -n "$from" ] || { echo "$lib: no profile"; continue; }
    our_names "$lib" > "$WORK/names" || true
    [ -s "$WORK/names" ] || { echo "$lib: not built yet"; continue; }
    "$LLVM/llvm-profdata" merge --sample --text -o "$WORK/in.txt" "$from" 2>/dev/null
    echo "$lib: $(python3 "$HERE/convert.py" "$WORK/in.txt" "$WORK/names" "$WORK/out.txt" | head -1)"
    "$LLVM/llvm-profdata" merge --sample --extbinary --compress-all-sections -o "$HERE/$lib.afdo" "$WORK/out.txt"
done
