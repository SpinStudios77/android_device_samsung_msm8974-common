#!/usr/bin/env python3
#
# Copyright (C) 2026 The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#
"""Makes Google's speed profiles (AutoFDO, collected on 64 bit phones) fit 32 bit code.

A profile names functions by their mangled names. Two things make them differ from ours:
  - integer types: size_t is "unsigned long" on 64 bit and "unsigned int" on 32 bit,
  - the number behind ".__uniq." of static functions: a hash of the source file's path.
A function that isn't found counts as "rarely used" and is compiled small and slow, so a profile that doesn't fit is worse than none.

Usage: convert.py profile.txt symbols.txt out.txt
  profile.txt  text form of the profile (llvm-profdata merge --sample --text)
  symbols.txt  names of all functions in the 32 bit object files, one per line
  out.txt      the same profile with our names
"""
import collections
import re
import subprocess
import sys

UNIQ = re.compile(r'\.__uniq\.(\d+)')
HEAD = re.compile(r'^([^\s:]\S*?):(\d+):(\d+)$')           # function:samples:calls
BODY = re.compile(r'^( +)([0-9.]+): (.*)$')                # line: samples [callee:samples...]  or  line: inlined function:samples


def demangle(names):
    """Turns mangled names into readable ones.
    @param names list of mangled names
    @return list of readable names in the same order"""
    out = subprocess.run(['c++filt'], input='\n'.join(names) + '\n', capture_output=True, text=True).stdout
    return out.split('\n')[:len(names)]


def norm(readable):
    """Removes from a readable name what differs between the platforms.
    @param readable demangled name
    @return comparable name"""
    s = re.sub(r' \[clone \.__uniq\.\d+\]|\.__uniq\.\d+', ' [static]', readable)
    s = re.sub(r'\bunsigned long(?! long)\b', 'unsigned int', s)
    s = re.sub(r'(?<!unsigned )(?<!long )\blong\b(?! long| double)', 'int', s)
    s = re.sub(r'(\d)ul\b', r'\1u', s)
    return re.sub(r'\b[eE][lL][fF]64_', 'elf32_', s)


def loose(normed):
    """Treats all integer types as equal: int64_t is "long" on 64 bit and "long long" on 32 bit.
    @param normed result of norm()
    @return name that is only good for a comparison that has exactly one hit"""
    return re.sub(r'\b(?:unsigned |signed )?(?:long long|long|int)\b', 'INT', normed)


def split_calls(rest):
    """Finds the function names behind a line number.
    @param rest text behind "line: "
    @return list of (name, samples)"""
    return [(m.group(1), int(m.group(2))) for m in re.finditer(r'(?:^| )([A-Za-z_$.][^\s:]*):(\d+)', rest)]


def main():
    """Reads the profile and our names, writes the profile with our names and prints how much of it fits before and after."""
    lines = open(sys.argv[1], errors='replace').read().split('\n')
    have = {s.strip() for s in open(sys.argv[2]) if s.strip()}
    used, top = set(), {}
    for line in lines:
        m = HEAD.match(line)
        if m:
            used.add(m.group(1))
            top[m.group(1)] = int(m.group(2))
            continue
        m = BODY.match(line)
        if m:
            used.update(n for n, _ in split_calls(m.group(3)))
    ours = collections.defaultdict(list)
    names = sorted(have)
    for n, d in zip(names, demangle(names)):
        ours[norm(d)].append(n)
    rest = sorted(used - have)
    new = {}
    for p, d in zip(rest, demangle(rest)):
        c = [n for n in ours.get(norm(d), []) if n not in used]
        if len(c) == 1:
            new[p] = c[0]
    # Second round for what is left, with all integer types equal.
    taken = used | set(new.values())
    wide, left = collections.defaultdict(list), collections.defaultdict(list)
    for k, v in ours.items():
        wide[loose(k)] += [n for n in v if n not in taken]
    rest2 = [p for p in rest if p not in new]
    for p, d in zip(rest2, demangle(rest2)):
        left[loose(norm(d))].append(p)
    for k, v in left.items():
        if len(v) == 1 and len(wide.get(k, [])) == 1:
            new[v[0]] = wide[k][0]
    # Static functions that are always inlined have no symbol; their file's number is known from the others.
    votes = collections.defaultdict(collections.Counter)
    for a, b in new.items():
        x, y = UNIQ.search(a), UNIQ.search(b)
        if x and y:
            votes[x.group(1)][y.group(1)] += 1
    known = {m.group(1) for m in map(UNIQ.search, have) if m}
    number = {x: c.most_common(1)[0][0] for x, c in votes.items() if x not in known}
    for p in rest:
        x = UNIQ.search(p)
        if p not in new and x and x.group(1) in number:
            new[p] = p.replace(x.group(0), '.__uniq.' + number[x.group(1)])

    def change(name):
        """@param name name in the profile  @return our name"""
        return new.get(name, name)

    with open(sys.argv[3], 'w') as out:
        merged = 0
        for line in lines:
            m = HEAD.match(line)
            if m:
                line = f'{change(m.group(1))}:{m.group(2)}:{m.group(3)}'
            else:
                m = BODY.match(line)
                if m:
                    line = f'{m.group(1)}{m.group(2)}: ' + re.sub(r'(^| )([A-Za-z_$.][^\s:]*)(:\d+)', lambda k: k.group(1) + change(k.group(2)) + k.group(3), m.group(3))
            out.write(line + '\n')
    total = sum(top.values()) or 1
    before = 100.0 * sum(v for n, v in top.items() if n in have) / total
    after = 100.0 * sum(v for n, v in top.items() if change(n) in have) / total
    print(f'{len(top)} functions, {len(new)} names changed ({len(number)} files with another number); fits: {before:.1f} % -> {after:.1f} % of the samples')
    lost = sorted((n for n in top if change(n) not in have), key=lambda n: -top[n])[:4]
    for n, d in zip(lost, demangle(lost)):
        print(f'     not here: {100.0 * top[n] / total:.1f} %  {d[:110]}')


main()