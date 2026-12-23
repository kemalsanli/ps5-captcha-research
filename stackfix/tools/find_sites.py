"""Finds the code that stackfix changes in decrypted engines.

    python3 tools/find_sites.py libSceNKWebKit.sprx [more files or folders]

Prints the offset for the table in src/stackfix.c, or why there is none. The
files must be decrypted (they start with \\x7fELF); this repository has none
and cannot give you one. Folders are searched for libSceNKWebKit.sprx.

Copyright (C) 2026 Kemal Sanlı
SPDX-License-Identifier: MIT
"""
import hashlib
import os
import struct
import sys

ENGINE = "libSceNKWebKit.sprx"

# JSC::StackFrame::toString(), from the check of sourceURL to the append of
# '@'; see src/stackfix.c for the instructions.
SIGNATURE = bytes.fromhex(
    "488b45884885c00f8449010000837804000f843f010000488b4590"
    "4885c0743e837804007438807dc800c6459840752e488b4db84885c97413"
    "8b45cc3b4104730b48837db0000f84")
JUMPS = ((31, 0x3e, 0x06), (37, 0x38, 0x00))

# The heart of it alone, with any frame offsets: shows a near miss when a
# compiler laid the function out differently.
HEART = bytes.fromhex("4885c0743e837804007438807d")


def segments(elf):
    """The loaded segments: (file offset, address, size, executable)."""
    if elf[:4] != b"\x7fELF" or elf[4] != 2:
        raise ValueError("not a decrypted 64-bit ELF")
    phoff, = struct.unpack_from("<Q", elf, 0x20)
    phnum, = struct.unpack_from("<H", elf, 0x38)
    out = []
    for i in range(phnum):
        kind, flags, off, va, _, size, _, _ = struct.unpack_from("<IIQQQQQQ", elf, phoff + 56 * i)
        if kind == 1:
            out.append((off, va, size, bool(flags & 1)))
    if not out:
        raise ValueError("an ELF without any segment to load")
    return out


def matches(elf, pattern=SIGNATURE):
    """Offsets from the module's base of every match in its code. A changed
    signature is found as well."""
    segs = segments(elf)
    base = min(va for _, va, _, _ in segs)
    head = pattern[:JUMPS[0][0]] if pattern is SIGNATURE else pattern
    found = []
    for off, va, size, code in segs:
        end = off + size - len(pattern) + len(head)     # all of it in this segment
        at = elf.find(head, off, end) if code else -1
        while at >= 0:
            if pattern is SIGNATURE:
                got = bytearray(elf[at:at + len(SIGNATURE)])
                for i, stock, fixed in JUMPS:
                    if i < len(got) and got[i] == fixed:
                        got[i] = stock
                if bytes(got) == SIGNATURE:
                    found.append(at - off + va - base)
            else:
                found.append(at - off + va - base)
            at = elf.find(head, at + 1, end)
    return found


def files(args):
    for a in args:
        if os.path.isdir(a):
            for folder, _, names in os.walk(a):
                if ENGINE in names:
                    yield os.path.join(folder, ENGINE)
        else:
            yield a


def main():
    if len(sys.argv) < 2:
        print(__doc__.strip())
        return 2
    bad = 0
    for path in files(sys.argv[1:]):
        with open(path, "rb") as f:
            elf = f.read()
        print(f"{path}\n  sha256 {hashlib.sha256(elf).hexdigest()}")
        try:
            found = matches(elf)
        except (ValueError, struct.error) as e:
            print(f"  {e}")
            bad = 1
            continue
        if len(found) == 1:
            print(f"  offset {found[0]:#x}")
        elif found:
            print(f"  {len(found)} matches ({', '.join(map(hex, found))}): not usable")
            bad = 1
        else:
            near = matches(elf, HEART)
            print("  no match: this engine has the newer format, or its code was laid out differently"
                  + (f" (similar code at {', '.join(map(hex, near))})" if near else ""))
    return bad


if __name__ == "__main__":
    sys.exit(main())
