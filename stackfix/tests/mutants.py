"""Checks the tests: breaks src/ in one way at a time and expects
tests/test_stackfix.c or tests/test_ps5.c to notice every time.

Usage: python3 tests/mutants.py [cc]

Copyright (C) 2026 Kemal Sanlı
SPDX-License-Identifier: MIT
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# How each file is built and run (as in the Makefile).
CORE = (["-std=c99", "tests/test_stackfix.c", "src/stackfix.c"], ["1", "60"])
PS5 = (["-std=gnu99", "-Dgetpid=test_getpid", "-Itests/stub", "-Itests/stub_bsd", "tests/test_ps5.c", "src/stackfix_ps5.c"], [])

# (what is broken, the text, its replacement)
MUTANTS = [
    ("jump 1 lands elsewhere", "#define JUMP_1_FIXED 0x06", "#define JUMP_1_FIXED 0x07"),
    ("jump 2 lands elsewhere", "#define JUMP_2_FIXED 0x00", "#define JUMP_2_FIXED 0x02"),
    ("a byte of the signature is wrong", "0x48, 0x8b, 0x45, 0x88,", "0x48, 0x8b, 0x45, 0x89,"),
    ("a table offset is wrong", "0x10c1e8e", "0x10c1e8f"),
    ("other code is changed as well",
     "if((have=stackfix_classify(buf)) == STACKFIX_CODE_OTHER) {\n    return 1;\n  }",
     "have = stackfix_classify(buf);"),
    ("a write is not checked", "return stackfix_classify(buf) == want ? 0 : -1;", "return 0;"),
    ("only one byte is written", "for(i = 0; i < 2; i++) {\n    unsigned char b",
     "for(i = 0; i < 1; i++) {\n    unsigned char b"),
    ("bytes that are right are written again", "if(buf[bytes[i].at] != b &&\n       mem->write",
     "if(mem->write"),
    ("two matches are good enough", "if(sf->search_hits != 1) {", "if(sf->search_hits < 1) {"),
    ("the search misses block borders", "size_t len = SEARCH_BLOCK + STACKFIX_SIG_LEN - 1, i;",
     "size_t len = SEARCH_BLOCK, i;"),
    ("the last block is not searched", "      len = SEARCH_BLOCK;\n      if(mem->read(",
     "      break;\n      if(mem->read("),
    ("it searches for ever", "if(sf->searches >= SEARCHES_MAX) {", "if(0) {"),
    ("a found place is not reused", "if(sf->found_offset) {", "if(0) {"),
    ("a reused pid passes for the old process",
     "now_running[k].start == sf->procs[i].proc.start) {", "1) {"),
    ("processes that ended are kept", "    if(k < n) {\n      if(kept != i) {",
     "    if(1) {\n      if(kept != i) {"),
    ("a fixed process is not looked at again", "e->next_ms = now + CHECK_AFTER_MS[0];",
     "e->next_ms = -1;"),
    ("an engine that moved is not looked for", "&base) || base == e->base) {", "&base) || 1) {"),
    ("it tries for ever", "if(++e->tries >= TRIES_MAX) {", "if(0) {"),
    ("it gives up at once", "#define TRIES_MAX        8", "#define TRIES_MAX        1"),
    ("off leaves the change", "stackfix_set(&mem, e->addr, 0) >= 0", "stackfix_set(&mem, e->addr, 1) >= 0"),
    ("off gives up on the first failure", "if(stackfix_set(&mem, e->addr, 0) >= 0 ||",
     "stackfix_set(&mem, e->addr, 0);\n      if(1 ||"),
    ("off gives up on a process that still has the change", "      if(e->tries < TRIES_MAX) {\n        e->tries++;\n      }",
     "      if(++e->tries >= TRIES_MAX) {\n        e->addr = 0;\n        continue;\n      }"),
    ("tries are not further and further apart", "((int64_t)TRY_AGAIN_MS << (e->tries - 1))", "TRY_AGAIN_MS"),
    ("a fixed process is read for ever", "e->checks < CHECKS ? now + CHECK_AFTER_MS[e->checks] : -1;",
     "now + CHECK_AFTER_MS[e->checks % CHECKS];"),
    ("off never slows down", "(e->tries < TRIES_MAX ? TRY_AGAIN_MS :", "(1 ? TRY_AGAIN_MS :"),
    ("off misses processes whose start time moved", "running[i++].start = sf->procs[k].proc.start;", "i++;"),
    ("a process that had the change already is counted", "    e->checks = was ? e->checks + 1 : 0;",
     "    sf->fixed += !was;\n    e->checks = was ? e->checks + 1 : 0;"),
    ("a read that failed once ends the search",
     "(end && !mem->read(mem->ctx, e->base + sf->search_pos, sf->buf,\n                        SEARCH_BLOCK))", "0"),
    ("one search without a match is believed", "if(end && e->ended != sf->search_pos) {",
     "if(end && sf->search_hits && e->ended != sf->search_pos) {"),
    ("one search with a match is believed", "if(end && e->ended != sf->search_pos) {",
     "if(end && !sf->search_hits && e->ended != sf->search_pos) {"),
    ("a switch waits for what failed before", "      e->tries = 0;\n      e->next_ms = 0;\n", ""),
    ("a switch that is on already starts over", "  if(on == sf->on) {\n    return;\n  }\n", ""),
    ("off waits for ever for a pid that was reused", "          base != e->base)) {", "          0)) {"),
    ("off gives up on a process whose engine is known", "          base != e->base)) {", "          1)) {"),
    ("a search goes on past a failed read", "      end = 1;\n", ""),
    ("an engine that is mapped late is not waited for", "    e->since_ms = now;                        /* it",
     "    /* it"),
    ("one that was never prepared can be on", "on = on && sf->ops;", "on = !!on;"),
    ("off keeps listing", "if(!sf->ops || (!sf->on && !sf->count)) {", "if(!sf->ops) {"),
    ("it waits too long for a starting process", "#define STACKFIX_BUSY_MS   10",
     "#define STACKFIX_BUSY_MS   100"),
    ("a search goes on after its process ended",
     "} else if(sf->search_pid == sf->procs[i].proc.pid) {", "} else if(0) {"),
    ("a small unknown engine is waited for for ever",
     "if(rc < 0 && now - e->since_ms < LOADING_SLOW_MS) {", "if(rc < 0) {"),
    ("a failed listing counts as no processes", "if(n < 0) {\n    sf->list_errors++;\n    return STACKFIX_ERROR_MS;",
     "if(n < 0) {\n    n = 0;"),
    ("the last pid is the highest in use", "if(!ps5->listed || start > ps5->top_start ||",
     "if(!ps5->listed || pid > ps5->top ||"),
    ("the last pid is forgotten when its process ends", "  ps5->count = 0;\n  for(off = 0;",
     "  ps5->count = 0;\n  ps5->listed = 0;\n  for(off = 0;"),
    ("only every process at once is looked for", "#define AHEAD   32", "#define AHEAD   16"),
    ("processes that have no name yet are missed", "#define BEHIND  64", "#define BEHIND  0"),
    ("the full listing is left out", "#define FULL_MS 10000", "#define FULL_MS 100000000"),
    ("two that start at once count as one", "     (start == ps5->top_start && pid > ps5->top)) {", "     0) {"),
    ("a longer listing is not read", "  } while(known);", "  } while(0);"),
    ("the size of the listing is asked for each time", "  ps5->list_size = off;\n", ""),
    ("it looks too often", "#define STACKFIX_WATCH_MS  100", "#define STACKFIX_WATCH_MS  40"),
    ("a pause is not noticed", "#define LATE_MS 500", "#define LATE_MS 100000"),
    ("names that come late are missed", "#define NEW_MS  500", "#define NEW_MS  100"),
    ("processes that are not new are asked for again", "    ps5->settled = ps5->seen;\n", ""),
    ("pids that start again are not new", "      ps5->settled = ps5->seen = pid > BEHIND ? pid - BEHIND : 0;\n", ""),
    ("the first look believes every name", "pid > BEHIND ? pid - BEHIND : 0;", "pid - 1;"),
    ("start times move with the clock", "  *start -= before;\n", ""),
    ("the clock is set while one process is asked for", "     start_time(getpid(), &after) || before != after) {", "     start_time(getpid(), &after)) {"),
    ("the clock is set while all are listed", "  if(start_time(getpid(), &after) || after != ours) {", "  if(start_time(getpid(), &after)) {"),
    ("processes that ended stay listed", "    ps5->count = kept;\n", ""),
    ("a read that copied nothing is believed", "    if(i < tail) {\n      return 0;\n    }", "    return 0;"),
    ("memory full of the mark counts as unread", "for(round = 0; round < 2; round++) {", "for(round = 0; round < 1; round++) {"),
    ("another process's modules are looked at", "     there != (uint32_t)pid) {", "     0) {"),
    ("firmware 6.00 is changed too", "kernel_get_fw_version() < STACKFIX_FIXED_SINCE", "kernel_get_fw_version() <= STACKFIX_FIXED_SINCE"),
]


def try_with(cc, sources, ps5):
    """Builds and runs one of the two tests with these sources. Returns why
    it failed, or None."""
    build, run = PS5 if ps5 else CORE
    with tempfile.TemporaryDirectory() as d:
        shutil.copytree(os.path.join(ROOT, "tests"), os.path.join(d, "tests"))
        os.mkdir(os.path.join(d, "src"))
        for n, text in sources.items():
            with open(os.path.join(d, "src", n), "w") as f:
                f.write(text)
        exe = os.path.join(d, "t")
        subprocess.run([cc, *build, "-O1", "-w", "-o", exe], check=True, cwd=d)
        try:
            r = subprocess.run([exe, *run], capture_output=True, text=True, timeout=60)
        except subprocess.TimeoutExpired:
            return "did not end"
        return r.stderr.strip().split("\n")[0] or "failed" if r.returncode else None


def main():
    cc = sys.argv[1] if len(sys.argv) > 1 else "cc"
    sources = {n: open(os.path.join(ROOT, "src", n)).read() for n in
               ("stackfix.c", "stackfix.h", "stackfix_ps5.c", "stackfix_ps5.h")}
    for ps5 in (False, True):    # or everything would count as caught
        why = try_with(cc, sources, ps5)
        if why:
            sys.exit(f"the tests fail without any change: {why}")
    missed = []
    for what, old, new in MUTANTS:
        name = next((n for n in sources if sources[n].count(old) == 1), None)
        if name is None:
            sys.exit(f"the text of '{what}' is not in the source exactly once")
        why = try_with(cc, {**sources, name: sources[name].replace(old, new)}, "_ps5" in name)
        print(f"{'caught' if why else 'MISSED':7} {what}" + (f": {why.split('failed: ')[-1]}" if why else ""))
        if not why:
            missed.append(what)
    print(f"{len(MUTANTS) - len(missed)} of {len(MUTANTS)} caught")
    return 1 if missed else 0


if __name__ == "__main__":
    sys.exit(main())
