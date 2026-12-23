"""Runs tests/engine_check on decrypted engines from your own dumps.

    python3 tests/test_engines.py <engine_check> <folder>

The folder has one folder for each firmware ("403", "5.50", ...) with
libSceNKWebKit.sprx somewhere below it. Firmwares before 6.00 must have the
code, later ones must not. No such file is part of this repository.

Copyright (C) 2026 Kemal Sanlı
SPDX-License-Identifier: MIT
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import find_sites  # noqa: E402


def main():
    check, root = sys.argv[1], sys.argv[2]
    done = failed = 0
    for name in sorted(os.listdir(root)):
        firmware = re.fullmatch(r"(\d{1,2})\.?(\d\d)", name)
        if not firmware:
            continue
        for path in find_sites.files([os.path.join(root, name)]):
            with open(path, "rb") as f:
                elf = f.read()
            if elf[:4] != b"\x7fELF":
                print(f"{name}: skipped, not decrypted")
                continue
            old = int(firmware[1]) < 6
            print(f"{name}: expected {'the old format' if old else 'nothing to change'}")
            sites = find_sites.matches(elf)
            r = subprocess.run([check, path, "found" if old else "none"])
            done += 1
            if r.returncode or len(sites) != int(old):
                print(f"  FAILED (find_sites.py: {[hex(s) for s in sites]})")
                failed += 1
    print(f"{done} engines, {failed} failed")
    return 1 if failed or not done else 0


if __name__ == "__main__":
    sys.exit(main())
