/* Runs src/stackfix.c on a real engine: loads a decrypted
   libSceNKWebKit.sprx as the console would lay it out, and checks that the
   code is recognized (by the table, and by a search without it), that
   exactly two bytes change, and that they change back.

     engine_check <file> found|none

   Copyright (C) 2026 Kemal Sanlı
   SPDX-License-Identifier: MIT  */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/stackfix.h"

#define BASE 0x802d40000ull
#define CHECK(x) do { if(!(x)) { \
    fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #x); \
    exit(1); } } while(0)

static unsigned char *g_mem, *g_copy;
static size_t g_size;
static int g_hide;            /* pretend that the table's places differ */

static uint64_t
le(const unsigned char *p, int n) {
  uint64_t v = 0;

  while(n--) {
    v = v << 8 | p[n];
  }
  return v;
}

static void
load(const char *path) {
  FILE *f = fopen(path, "rb");
  unsigned char *file;
  long size;
  int i, n;

  CHECK(f && !fseek(f, 0, SEEK_END) && (size=ftell(f)) > 64);
  rewind(f);
  CHECK((file=malloc((size_t)size)) &&
        fread(file, 1, (size_t)size, f) == (size_t)size);
  fclose(f);
  CHECK(!memcmp(file, "\177ELF\2", 5));
  n = (int)le(file + 0x38, 2);
  for(i = 0; i < 2 * n; i++) {
    const unsigned char *ph = file + le(file + 0x20, 8) + 56 * (i % n);
    uint64_t off = le(ph + 8, 8), va = le(ph + 16, 8), len = le(ph + 32, 8);

    if(le(ph, 4) != 1) {
      continue;
    }
    if(i < n) {                /* first the size, then the segments */
      g_size = va + le(ph + 40, 8) > g_size ?
        (size_t)(va + le(ph + 40, 8)) : g_size;
      continue;
    }
    if(!g_mem) {
      g_size = (g_size + 0x3fff) & ~(size_t)0x3fff;
      CHECK((g_mem=calloc(1, g_size)) && (g_copy=malloc(g_size)));
    }
    CHECK(off + len <= (uint64_t)size && va + len <= g_size);
    memcpy(g_mem + va, file + off, (size_t)len);
  }
  free(file);
  CHECK(g_mem);
  memcpy(g_copy, g_mem, g_size);
}

static int
op_list(void *ctx, int64_t now, stackfix_proc_t *out, int max) {
  (void)ctx;
  (void)now;
  (void)max;
  out[0].pid = 100;
  out[0].start = 1;
  return 1;
}

static int
op_engine(void *ctx, int pid, uint64_t *base) {
  (void)ctx;
  (void)pid;
  *base = BASE;
  return 0;
}

static int
op_read(void *ctx, int pid, uint64_t addr, void *buf, size_t len) {
  (void)ctx;
  (void)pid;
  if(addr < BASE || addr - BASE + len > g_size) {
    return -1;
  }
  memcpy(buf, g_mem + (addr - BASE), len);
  if(g_hide && len == STACKFIX_SIG_LEN) {
    int i;

    for(i = 0; i < stackfix_engine_count; i++) {
      if(addr - BASE == stackfix_engines[i].offset && g_hide-- > 0) {
        memset(buf, 0, len);
      }
    }
  }
  return 0;
}

static int
op_write(void *ctx, int pid, uint64_t addr, const void *buf, size_t len) {
  (void)ctx;
  (void)pid;
  CHECK(addr >= BASE && addr - BASE + len <= g_size && len == 1);
  memcpy(g_mem + (addr - BASE), buf, len);
  return 0;
}

static int
differences(void) {
  size_t i;
  int n = 0;

  for(i = 0; i < g_size; i++) {
    n += g_mem[i] != g_copy[i];
  }
  return n;
}

static void
run(stackfix_t *sf, int found) {
  static const stackfix_ops_t ops = {
    op_list, op_engine, op_read, op_write, NULL
  };
  int64_t now = 0;

  stackfix_init(sf, &ops);
  stackfix_enable(sf, 1);
  while(now < 20000) {
    now += stackfix_tick(sf, now);
  }
  CHECK(sf->fixed == (unsigned)found && sf->unsupported == !found &&
        !sf->failed);
  CHECK(differences() == 2 * found);
  if(found) {
    printf("  %s: offset 0x%x\n", sf->firmware,
           (unsigned)(sf->procs[0].addr - BASE));
  }
  stackfix_enable(sf, 0);
  while(sf->count) {
    now += stackfix_tick(sf, now);
  }
  CHECK(!differences());
}

int
main(int argc, char **argv) {
  static stackfix_t sf;
  int found;

  CHECK(argc == 3);
  found = !strcmp(argv[2], "found");
  load(argv[1]);
  run(&sf, found);
  if(found) {
    g_hide = 2 * stackfix_engine_count;       /* it searches twice */
    run(&sf, 1);
    CHECK(!strcmp(sf.firmware, "found by search"));
  }
  return 0;
}
