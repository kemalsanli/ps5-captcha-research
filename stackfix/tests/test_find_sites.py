"""Tests tools/find_sites.py and engine_check on small made-up engines, so
that both also run where no real engine is at hand.

    python3 tests/test_find_sites.py <engine_check>

Copyright (C) 2026 Kemal Sanlı
SPDX-License-Identifier: MIT
"""
import os
import random
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import find_sites  # noqa: E402

TOOL = os.path.join(ROOT, "tools", "find_sites.py")
CODE = 0x40000
DATA = 0x8000


def engine(sites=(), data_sites=(), change=None):
    """A minimal ELF with a code and a data segment."""
    rng = random.Random(7)
    body = bytearray(rng.randbytes(CODE + DATA))
    for at in list(sites) + [CODE + a for a in data_sites]:
        body[at:at + len(find_sites.SIGNATURE)] = find_sites.SIGNATURE
    for at, value in (change or {}).items():
        body[at] = value
    head = bytearray(0x4000)
    head[:16] = b"\x7fELF\x02\x01\x01" + bytes(9)
    struct.pack_into("<Q", head, 0x20, 64)
    struct.pack_into("<H", head, 0x38, 2)
    struct.pack_into("<IIQQQQQQ", head, 64, 1, 5, 0x4000, 0, 0, CODE, CODE, 0x4000)
    struct.pack_into("<IIQQQQQQ", head, 120, 1, 4, 0x4000 + CODE, CODE, 0, DATA, DATA, 0x4000)
    return bytes(head + body)


def main():
    check = sys.argv[1]
    sig = find_sites.SIGNATURE
    j1, j2 = find_sites.JUMPS[0], find_sites.JUMPS[1]
    assert len(sig) == 72 and sig[j1[0]] == j1[1] and sig[j2[0]] == j2[1]
    cases = [
        ("one", engine([0x12345]), [0x12345], "found"),
        ("at a page border", engine([0x4000 - 40]), [0x4000 - 40], "found"),
        ("at the very end of the code", engine([CODE - 72]), [CODE - 72], "found"),
        ("half of it in the next segment", engine([CODE - 50]), [], None),
        ("none", engine(), [], "none"),
        ("twice", engine([0x5000, 0x9000]), [0x5000, 0x9000], "none"),
        ("one byte off", engine([0x5000], change={0x5000 + 50: 0}), [], "none"),
        ("already changed", engine([0x5000], change={0x5000 + j1[0]: j1[2], 0x5000 + j2[0]: j2[2]}), [0x5000], None),
    ]
    with tempfile.TemporaryDirectory() as d:
        for name, elf, want, verdict in cases:
            path = os.path.join(d, "libSceNKWebKit.sprx")
            with open(path, "wb") as f:
                f.write(elf)
            assert find_sites.matches(elf) == want, name
            r = subprocess.run([sys.executable, TOOL, d], capture_output=True, text=True)
            assert r.returncode == (1 if len(want) > 1 else 0), (name, r.stdout, r.stderr)
            assert ("  offset " in r.stdout) == (len(want) == 1), (name, r.stdout)
            assert not want or f"{want[0]:#x}" in r.stdout, (name, r.stdout)
            if verdict:
                r = subprocess.run([check, path, verdict], capture_output=True, text=True)
                assert r.returncode == 0, (name, r.stderr)
        # Only code counts, not a copy in a data segment.
        assert find_sites.matches(engine([], [0x100])) == []
        # Files that are not decrypted are named, not guessed at.
        with open(path, "wb") as f:
            f.write(b"\x54\x14\xf5\xee" + bytes(4096))
        r = subprocess.run([sys.executable, TOOL, path], capture_output=True, text=True)
        assert r.returncode == 1 and "not a decrypted" in r.stdout
        with open(path, "wb") as f:
            f.write(engine()[:100])
        r = subprocess.run([sys.executable, TOOL, path], capture_output=True, text=True)
        assert r.returncode == 1 and not r.stderr, r.stderr
    print(f"find_sites: all tests passed ({len(cases)} made-up engines)")


if __name__ == "__main__":
    main()
