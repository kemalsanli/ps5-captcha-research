/* Tests of src/stackfix.c against a made-up console: processes with an
   engine in their memory, which start late, end early, get their pid reused
   and whose memory cannot always be read or written.

   Every write is checked as it happens: it has to be one byte, at one of
   the two places, inside a signature. Anything else ends the test.

     test_stackfix [seed [rounds]]

   Copyright (C) 2026 Kemal Sanlı
   SPDX-License-Identifier: MIT  */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/stackfix.h"

#define CHECK(x) do { if(!(x)) { \
    fprintf(stderr, "%s:%d: failed: %s (seed %u)\n", __FILE__, __LINE__, #x, \
            g_seed); exit(1); } } while(0)

static unsigned g_seed;

static unsigned
rnd(unsigned n) {
  static unsigned long long s;
  static unsigned seeded;

  if(seeded != g_seed) {
    seeded = g_seed;
    s = g_seed * 0x9e3779b97f4a7c15ull + 1;
  }
  s ^= s << 13;
  s ^= s >> 7;
  s ^= s << 17;
  return (unsigned)(s >> 33) % n;
}


/* ---- the made-up console ------------------------------------------------ */

#define CODE_SIZE 0x1400000u   /* past every offset in the table */
#define BASE         0x800000000ull

typedef struct fake {
  int pid;
  unsigned long long base;     /* another one for each process */
  int64_t start;
  int64_t mapped_ms;           /* when its engine appears */
  uint32_t site;               /* where the code is, 0 = nowhere */
  uint32_t twin;               /* a second copy, 0 = none */
  uint32_t code_size;
  unsigned char jump[2], twin_jump[2];
  int unreadable, unwritable;  /* how many more times it fails */
  int deaf;                    /* writes "succeed" without any effect */
  int half;                    /* the second byte cannot be changed */
  uint32_t bad_at;             /* reads of this byte fail ... */
  int bad;                     /* ... this many times */
  uint32_t early_size;         /* until grown_ms only this much is mapped */
  int64_t grown_ms;
} fake_t;

static fake_t g_procs[64];
static int g_count;
static int64_t g_now;
static int g_list_fails, g_lists, g_reads, g_writes;

/* The signature, written out again so that a slip in the source shows. */
static const char SIG_HEX[] =
  "488b45884885c00f8449010000837804000f843f010000488b4590"
  "4885c0743e837804007438807dc800c6459840752e488b4db84885c97413"
  "8b45cc3b4104730b48837db0000f84";

static unsigned char
sig(int i) {
  unsigned v;

  sscanf(SIG_HEX + 2 * i, "%2x", &v);
  return (unsigned char)v;
}

static fake_t *
find(int pid) {
  int i;

  for(i = 0; i < g_count; i++) {
    if(g_procs[i].pid == pid) {
      return &g_procs[i];
    }
  }
  return NULL;
}

static fake_t *
born(int pid, int64_t mapped_after, uint32_t site) {
  fake_t *p = &g_procs[g_count++];
  static int64_t starts = 1000;

  memset(p, 0, sizeof(*p));
  p->pid = pid;
  p->start = ++starts;
  p->base = BASE + (unsigned long long)(starts % 5000) * 0x2000000;
  p->mapped_ms = g_now + mapped_after;
  p->site = site;
  p->code_size = CODE_SIZE;
  p->jump[0] = p->twin_jump[0] = 0x3e;
  p->jump[1] = p->twin_jump[1] = 0x38;
  return p;
}

static void
dies(int pid) {
  fake_t *p = find(pid);

  CHECK(p);
  *p = g_procs[--g_count];
}

static unsigned char
code_at(const fake_t *p, uint32_t off) {
  uint32_t at;
  int k;

  for(k = 0; k < 2; k++) {
    at = k ? p->twin : p->site;
    if(at && off >= at && off < at + STACKFIX_SIG_LEN) {
      const unsigned char *j = k ? p->twin_jump : p->jump;

      return off - at == STACKFIX_JUMP_1 ? j[0] :
             off - at == STACKFIX_JUMP_2 ? j[1] : sig((int)(off - at));
    }
  }
  /* The rest starts like the signature now and then. */
  return off % 97 == 0 ? 0x48 : off % 97 == 1 ? 0x8b :
         (unsigned char)(off * 31 + (off >> 9));
}

static int
op_list(void *ctx, int64_t now, stackfix_proc_t *out, int max) {
  int i;

  (void)ctx;
  (void)now;
  g_lists++;
  if(g_list_fails) {
    g_list_fails--;
    return -1;
  }
  for(i = 0; i < g_count && i < max; i++) {
    out[i].pid = g_procs[i].pid;
    out[i].start = g_procs[i].start;
  }
  return i;
}

static int
op_engine(void *ctx, int pid, uint64_t *base) {
  fake_t *p = find(pid);

  (void)ctx;
  if(!p || g_now < p->mapped_ms) {
    return -1;
  }
  *base = p->base;
  return 0;
}

static int
op_read(void *ctx, int pid, uint64_t addr, void *buf, size_t len) {
  fake_t *p = find(pid);
  uint64_t off;
  size_t i;

  (void)ctx;
  g_reads++;
  memset(buf, 0xa5, len);      /* what a failed read leaves is worthless */
  if(!p || g_now < p->mapped_ms || addr < p->base) {
    return -1;
  }
  if(p->unreadable) {
    p->unreadable--;
    return -1;
  }
  off = addr - p->base;
  if(off + len > (g_now < p->grown_ms ? p->early_size : p->code_size)) {
    return -1;
  }
  if(p->bad && off <= p->bad_at && off + len > p->bad_at) {
    p->bad--;
    return -1;
  }
  for(i = 0; i < len; i++) {
    ((unsigned char *)buf)[i] = code_at(p, (uint32_t)(off + i));
  }
  return 0;
}

static int
op_write(void *ctx, int pid, uint64_t addr, const void *buf, size_t len) {
  fake_t *p = find(pid);
  uint64_t off;
  unsigned char b = *(const unsigned char *)buf;
  int which;

  (void)ctx;
  g_writes++;
  if(!p) {
    return -1;
  }
  CHECK(g_now >= p->mapped_ms && addr >= p->base);
  off = addr - p->base;
  CHECK(len == 1 && p->site);
  CHECK(off == p->site + STACKFIX_JUMP_1 || off == p->site + STACKFIX_JUMP_2);
  which = off == p->site + STACKFIX_JUMP_2;
  CHECK(which ? b == 0x00 || b == 0x38 : b == 0x06 || b == 0x3e);
  if(p->unwritable) {
    p->unwritable--;
    return -1;
  }
  if(p->half && which) {
    return -1;
  }
  if(!p->deaf) {
    p->jump[which] = b;
  }
  return 0;
}

static const stackfix_ops_t OPS = {
  op_list, op_engine, op_read, op_write, NULL
};

static int
is_fixed(const fake_t *p) {
  return p->jump[0] == 0x06 && p->jump[1] == 0x00;
}

static int
is_stock(const fake_t *p) {
  return p->jump[0] == 0x3e && p->jump[1] == 0x38;
}

static void
fresh(stackfix_t *sf) {
  g_count = 0;
  g_now = 5000;
  g_list_fails = g_lists = g_reads = g_writes = 0;
  stackfix_init(sf, &OPS);
}

static void
run(stackfix_t *sf, int64_t ms) {
  int64_t end = g_now + ms;

  while(g_now < end) {
    int wait = stackfix_tick(sf, g_now);

    CHECK(wait > 0 && wait <= 1000);
    CHECK(sf->count >= 0 && sf->count <= STACKFIX_MAX_PROCS);
    g_now += wait;
  }
}


/* ---- the tests ---------------------------------------------------------- */

#define SITE_403 0x12c39ce

static void
test_code(void) {
  unsigned char code[STACKFIX_SIG_LEN];
  int i, v;

  CHECK(strlen(SIG_HEX) == 2 * STACKFIX_SIG_LEN);
  for(i = 0; i < STACKFIX_SIG_LEN; i++) {
    code[i] = sig(i);
  }
  CHECK(stackfix_classify(code) == STACKFIX_CODE_STOCK);

  /* Both are short je instructions. As shipped they go to the same place;
     changed, both go to the cmp that starts append('@'). */
  CHECK(code[STACKFIX_JUMP_1 - 1] == 0x74 && code[STACKFIX_JUMP_2 - 1] == 0x74);
  CHECK(STACKFIX_JUMP_1 + 1 + 0x3e == STACKFIX_JUMP_2 + 1 + 0x38);
  CHECK(STACKFIX_JUMP_1 + 1 + 0x06 == STACKFIX_JUMP_2 + 1 + 0x00);
  CHECK(code[STACKFIX_JUMP_2 + 1] == 0x80 && code[STACKFIX_JUMP_2 + 2] == 0x7d);

  code[STACKFIX_JUMP_1] = 0x06;
  CHECK(stackfix_classify(code) == STACKFIX_CODE_PARTIAL);
  code[STACKFIX_JUMP_2] = 0x00;
  CHECK(stackfix_classify(code) == STACKFIX_CODE_FIXED);
  code[STACKFIX_JUMP_1] = 0x3e;
  CHECK(stackfix_classify(code) == STACKFIX_CODE_PARTIAL);
  code[STACKFIX_JUMP_2] = 0x38;

  /* Any other value of any byte is other code. */
  for(i = 0; i < STACKFIX_SIG_LEN; i++) {
    for(v = 0; v < 256; v++) {
      stackfix_code_t c;

      if(v == sig(i)) {
        continue;
      }
      code[i] = (unsigned char)v;
      c = stackfix_classify(code);
      CHECK(c == ((i == STACKFIX_JUMP_1 && v == 0x06) ||
                  (i == STACKFIX_JUMP_2 && v == 0x00) ?
                  STACKFIX_CODE_PARTIAL : STACKFIX_CODE_OTHER));
      code[i] = sig(i);
    }
  }
}

/* Where tools/find_sites.py finds the code in the engines. */
static const struct { const char *firmware; uint32_t offset; } PLACES[] = {
  { "1.00", 0x1265b91 }, { "3.20", 0x011a0de }, { "4.03", 0x12c39ce },
  { "4.50", 0x12c39ce }, { "4.51", 0x12c39ce }, { "5.02", 0x10c1e8e },
  { "5.10", 0x10c1e8e }, { "5.50", 0x10c4fde }
};

static void
test_table(void) {
  size_t i;
  int k;

  for(i = 0; i < sizeof(PLACES) / sizeof(PLACES[0]); i++) {
    for(k = 0; k < stackfix_engine_count; k++) {
      if(strstr(stackfix_engines[k].firmware, PLACES[i].firmware)) {
        CHECK(stackfix_engines[k].offset == PLACES[i].offset);
        break;
      }
    }
    CHECK(k < stackfix_engine_count);
  }
}

/* stackfix_set() alone, on code that is not the one it knows. */
static int
one_read(void *ctx, uint64_t addr, void *buf, size_t len) {
  (void)addr;
  memcpy(buf, ctx, len);
  return 0;
}

static int
one_write(void *ctx, uint64_t addr, const void *buf, size_t len) {
  (void)ctx;
  (void)addr;
  (void)buf;
  (void)len;
  CHECK(!"a write to unknown code");
  return -1;
}

static void
test_other_code(void) {
  unsigned char code[STACKFIX_SIG_LEN];
  stackfix_mem_t mem = { one_read, one_write, code };
  int i, k;

  for(i = 0; i < STACKFIX_SIG_LEN; i++) {
    for(k = 0; k < STACKFIX_SIG_LEN; k++) {
      code[k] = sig(k);
    }
    code[i] ^= 0x80;
    CHECK(stackfix_set(&mem, 0x1000, 1) == 1);
    CHECK(stackfix_set(&mem, 0x1000, 0) == 1);
  }
}

static void
test_every_engine(void) {
  int i;

  for(i = 0; i < stackfix_engine_count; i++) {
    stackfix_t sf;
    fake_t *p;

    fresh(&sf);
    stackfix_enable(&sf, 1);
    p = born(100, 0, stackfix_engines[i].offset);
    CHECK(stackfix_tick(&sf, g_now) == STACKFIX_WATCH_MS);
    CHECK(is_fixed(p) && sf.fixed == 1 && g_writes == 2);
    CHECK(sf.firmware == stackfix_engines[i].firmware);
    run(&sf, 10000);
    CHECK(sf.fixed == 1 && !sf.refixed && !sf.failed && g_writes == 2);
    g_reads = 0;
    run(&sf, 60000);
    CHECK(!g_reads);           /* it is not read for ever */
    stackfix_enable(&sf, 0);
    run(&sf, 1000);
    CHECK(is_stock(p) && !sf.count && g_writes == 4);
  }
}

static void
test_off_does_nothing(void) {
  static stackfix_t never;
  stackfix_t sf;

  /* Nobody called stackfix_init(): the firmware does not need it. */
  stackfix_enable(&never, 1);
  CHECK(!never.on && stackfix_tick(&never, 1000) == STACKFIX_OFF_MS);

  fresh(&sf);
  born(100, 0, SITE_403);
  run(&sf, 60000);
  CHECK(!g_lists && !g_reads && !g_writes && !sf.count);
}

static void
test_loading(void) {
  stackfix_t sf;
  fake_t *p;

  /* The engine appears 130 ms after the process, as on a console: it is
     fixed within one busy interval of that. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 130, SITE_403);
  for(;;) {
    int wait = stackfix_tick(&sf, g_now);

    if(is_fixed(p)) {
      break;
    }
    g_now += wait;
  }
  CHECK(g_now < 5000 + 130 + 15);

  /* One that loads it much later, and not all at once. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 25000, SITE_403);
  p->early_size = 0x8000;
  p->grown_ms = g_now + 26500;
  run(&sf, 28000);
  CHECK(is_fixed(p) && !sf.unsupported && !sf.searches);

  /* One that never loads it costs little and is never written to. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  born(100, 1000000000, SITE_403);
  run(&sf, 120000);
  CHECK(sf.count == 1 && sf.procs[0].state == STACKFIX_LOADING && !g_writes);
  CHECK(stackfix_tick(&sf, g_now) == STACKFIX_WATCH_MS);
}

static void
test_already_fixed(void) {
  stackfix_t sf;
  fake_t *p;

  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  p->jump[0] = 0x06;
  p->jump[1] = 0x00;
  run(&sf, 5000);
  CHECK(is_fixed(p) && !g_writes && !sf.fixed && !sf.refixed);
  CHECK(sf.count == 1 && sf.procs[0].state == STACKFIX_FIXED);
  p->jump[0] = 0x3e;           /* nobody looks after five seconds */
  g_now += 5000;
  run(&sf, 5000);
  CHECK(!g_writes);
  p->jump[0] = 0x06;
  stackfix_enable(&sf, 0);     /* but off takes it back */
  run(&sf, 100);
  CHECK(is_stock(p) && !sf.count);

  /* Half of it, as an interrupted run would leave it. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  p->jump[1] = 0x00;
  run(&sf, 5000);
  CHECK(is_fixed(p) && g_writes == 1);
}

static void
test_mapped_anew(void) {
  stackfix_t sf;
  fake_t *p;

  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  run(&sf, 50);
  CHECK(is_fixed(p));
  p->jump[0] = 0x3e;
  p->jump[1] = 0x38;
  run(&sf, 3000);
  CHECK(is_fixed(p) && sf.fixed == 1 && sf.refixed == 1);

  /* The same, at another address, and not all of it at once. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  run(&sf, 50);
  CHECK(is_fixed(p));
  p->base += 0x4000000;
  p->jump[0] = 0x3e;
  p->jump[1] = 0x38;
  p->early_size = 0x4000;
  p->grown_ms = g_now + 500;
  run(&sf, 3000);
  CHECK(is_fixed(p) && sf.fixed == 1 && sf.refixed == 1);
  CHECK(!sf.unsupported && !sf.failed);
  stackfix_enable(&sf, 0);
  run(&sf, 100);
  CHECK(is_stock(p) && !sf.count);
}

static void
test_failures(void) {
  stackfix_t sf;
  fake_t *p;

  /* A few failures are waited out. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  p->unreadable = 9;
  p->unwritable = 3;
  run(&sf, 5000);
  CHECK(is_fixed(p) && sf.fixed == 1 && !sf.failed);

  /* Writes that never work end in one failure, not in endless tries. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  p->unwritable = 1 << 30;
  run(&sf, 1000);
  CHECK(g_writes == 5);        /* after 0, 50, 150, 350 and 750 ms */
  run(&sf, 60000);
  CHECK(is_stock(p) && sf.failed == 1 && !sf.fixed && g_writes == 8);
  CHECK(sf.procs[0].state == STACKFIX_FAILED);

  /* One byte went in, the other never does: off takes that one back too,
     although the process had been given up. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  p->half = 1;
  run(&sf, 60000);
  CHECK(p->jump[0] == 0x06 && p->jump[1] == 0x38 && sf.failed == 1);
  stackfix_enable(&sf, 0);
  run(&sf, 100);
  CHECK(is_stock(p) && !sf.count);

  /* So do writes that claim to work. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  p->deaf = 1;
  run(&sf, 60000);
  CHECK(sf.failed == 1 && !sf.fixed && g_writes < 40);

  /* The processes cannot be listed for a while. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  g_list_fails = 5;
  CHECK(stackfix_tick(&sf, g_now) == STACKFIX_ERROR_MS && sf.list_errors == 1);
  run(&sf, 10000);
  CHECK(is_fixed(p) && !sf.list_errors);
}

static void
test_off(void) {
  stackfix_t sf;
  fake_t *p, *q;

  /* Off while one is still loading and one cannot be written at first. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  q = born(101, 500, SITE_403);
  run(&sf, 100);
  CHECK(is_fixed(p) && is_stock(q));
  p->unwritable = 3;
  stackfix_enable(&sf, 0);
  run(&sf, 2000);
  CHECK(is_stock(p) && is_stock(q) && !sf.count);
  g_lists = 0;
  run(&sf, 10000);
  CHECK(!g_lists && is_stock(q));

  /* On again: both. */
  stackfix_enable(&sf, 1);
  run(&sf, 1000);
  CHECK(is_fixed(p) && is_fixed(q));

  /* Off and on before the next tick changes nothing. */
  g_writes = 0;
  stackfix_enable(&sf, 0);
  stackfix_enable(&sf, 1);
  run(&sf, 1000);
  CHECK(!g_writes && is_fixed(p) && is_fixed(q));

  /* On again in the middle of putting it back. */
  p->unwritable = 5;
  stackfix_enable(&sf, 0);
  stackfix_tick(&sf, g_now);
  CHECK(is_fixed(p) && is_stock(q));
  stackfix_enable(&sf, 1);
  run(&sf, 5000);
  CHECK(is_fixed(p) && is_fixed(q));

  /* Off when a process that was fixed has ended, or cannot be changed:
     that one stays in the list for as long as it has the change. */
  dies(100);
  q = find(101);
  q->unwritable = 1 << 30;
  stackfix_enable(&sf, 0);
  run(&sf, 5000);
  CHECK(is_fixed(q) && sf.count == 1 && sf.procs[0].proc.pid == 101);
  g_writes = 0;
  run(&sf, 60000);
  CHECK(sf.count == 1 && g_writes >= 30 && g_writes <= 61);
  CHECK(stackfix_tick(&sf, g_now) == STACKFIX_OFF_MS);
  q->unwritable = 0;
  run(&sf, 1500);
  CHECK(is_stock(q) && !sf.count);

  /* The same, and it ends. */
  stackfix_enable(&sf, 1);
  run(&sf, 100);
  CHECK(is_fixed(q));
  q->unwritable = 1 << 30;
  stackfix_enable(&sf, 0);
  run(&sf, 5000);
  CHECK(sf.count == 1);
  dies(101);
  run(&sf, 600);
  CHECK(!sf.count);
  g_lists = 0;
  run(&sf, 5000);
  CHECK(!g_lists);
}

/* The start times of running processes change when a clock is set, unless
   the caller sees to it that they do not. Off still finds them all. */
static void
test_start_times_move(void) {
  stackfix_t sf;
  fake_t *p, *q;

  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  q = born(101, 0, SITE_403);
  run(&sf, 3000);
  CHECK(is_fixed(p) && is_fixed(q));
  p->start += 4680000;
  q->start += 4680000;
  stackfix_enable(&sf, 0);
  run(&sf, 100);
  CHECK(is_stock(p) && is_stock(q) && !sf.count);

  stackfix_enable(&sf, 1);
  run(&sf, 3000);
  p->start -= 4680000;
  q->start -= 4680000;
  run(&sf, 3000);
  CHECK(is_fixed(p) && is_fixed(q) && sf.fixed == 4 && sf.count == 2);
}

/* The console has other things to do. */
static void
test_little_work(void) {
  stackfix_t sf;

  fresh(&sf);
  stackfix_enable(&sf, 1);
  run(&sf, 10000);             /* no browser */
  CHECK(g_lists <= 101 && !g_reads);
  born(100, 0, SITE_403);
  run(&sf, 5000);
  g_lists = g_reads = 0;
  run(&sf, 10000);             /* an open page that has the change */
  CHECK(g_lists <= 101 && !g_reads);
}

static void
test_pid_reuse(void) {
  stackfix_t sf;
  fake_t *p;

  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  run(&sf, 5000);
  CHECK(is_fixed(p));
  dies(100);
  p = born(100, 0, SITE_403);
  run(&sf, 100);
  CHECK(is_fixed(p) && sf.fixed == 2);

  /* Reused while it is being switched off: the new one is left alone. */
  dies(100);
  p = born(100, 0, SITE_403);
  g_writes = 0;
  stackfix_enable(&sf, 0);
  run(&sf, 1000);
  CHECK(is_stock(p) && !g_writes && !sf.count);

  /* The same, and its engine is mapped only later. */
  stackfix_enable(&sf, 1);
  run(&sf, 5000);
  CHECK(is_fixed(p));
  dies(100);
  p = born(100, 700, SITE_403);
  g_writes = 0;
  stackfix_enable(&sf, 0);
  run(&sf, 600);
  CHECK(sf.count == 1);        /* not known yet whose it is */
  run(&sf, 1200);
  CHECK(is_stock(p) && !g_writes && !sf.count);
}

/* What failed in one direction does not delay the other. */
static void
test_a_switch_waits_for_nothing(void) {
  stackfix_t sf;
  fake_t *p;
  int i;

  for(i = 0; i < 9; i++) {
    fresh(&sf);
    stackfix_enable(&sf, 1);
    p = born(100, 0, SITE_403);
    p->half = 1;               /* one byte of two: again, and again later */
    run(&sf, 60 << i);
    CHECK(p->jump[0] == 0x06 && p->jump[1] == 0x38);
    p->half = 0;
    stackfix_enable(&sf, 0);
    run(&sf, 50);
    CHECK(is_stock(p) && !sf.count);

    stackfix_enable(&sf, 1);
    run(&sf, 100);
    CHECK(is_fixed(p));
    p->unwritable = 1 << 30;
    stackfix_enable(&sf, 0);
    run(&sf, 60 << i);
    CHECK(sf.count == 1 && is_fixed(p));
    p->jump[0] = 0x3e;         /* only half of it is back */
    p->unwritable = 0;
    stackfix_enable(&sf, 1);
    run(&sf, 50);
    CHECK(is_fixed(p));
    run(&sf, 5000);
    stackfix_enable(&sf, 1);   /* it is on: nothing starts over */
    g_reads = 0;
    run(&sf, 50);
    CHECK(!g_reads);
  }
}

static void
test_search(void) {
  static const uint32_t places[] = {
    STACKFIX_BLOCK - 1, STACKFIX_BLOCK - STACKFIX_SIG_LEN,
    STACKFIX_BLOCK - STACKFIX_SIG_LEN + 1, STACKFIX_BLOCK, 0x123456,
    CODE_SIZE - STACKFIX_SIG_LEN
  };
  stackfix_t sf;
  fake_t *p, *q;
  size_t i;

  for(i = 0; i < sizeof(places) / sizeof(places[0]); i++) {
    fresh(&sf);
    stackfix_enable(&sf, 1);
    p = born(100, 0, places[i]);
    q = born(101, 0, places[i]);
    run(&sf, 5000);
    CHECK(is_fixed(p) && is_fixed(q) && sf.fixed == 2 && !sf.searches);
    CHECK(sf.found_offset == places[i]);
    CHECK(!strcmp(sf.firmware, "found by search"));

    /* The next one is quick: the place is known now. */
    g_reads = 0;
    p = born(102, 0, places[i]);
    run(&sf, 50);
    CHECK(is_fixed(p) && g_reads < 20);
  }

  /* No such code, and code that is there twice: nothing is written, and it
     is not searched for ever. */
  for(i = 0; i < 2; i++) {
    int k;

    fresh(&sf);
    stackfix_enable(&sf, 1);
    for(k = 0; k < 10; k++) {
      p = born(200 + k, 0, i ? 0x200000 : 0);
      p->twin = i ? 0x700000 : 0;
      run(&sf, 3000);
      CHECK(sf.procs[k].state == STACKFIX_UNSUPPORTED);
    }
    CHECK(!g_writes && sf.unsupported == 10 && sf.searches == 3);
  }

  /* An unknown engine that is smaller than the known ones, and one that is
     listed but can never be read. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, 0x50000);
  p->code_size = 0x100000;
  run(&sf, 15000);
  CHECK(is_fixed(p));
  for(i = 0; i < 3; i++) {     /* the next ones do not wait for it */
    p = born(101 + (int)i, 120, 0x50000);
    p->code_size = 0x100000;
    run(&sf, 160);
    CHECK(is_fixed(p));
  }

  /* Reads that fail once in a search are not the end of the code: at the
     border of two blocks, just where the code is, and in the middle. */
  for(i = 1; i < 6; i++) {
    fresh(&sf);
    stackfix_enable(&sf, 1);
    p = born(100, 0, 40 * STACKFIX_BLOCK - 20);
    p->bad_at = i < 3 ? 40 * STACKFIX_BLOCK + 5 : 90 * STACKFIX_BLOCK + 500;
    p->bad = (int)i;
    run(&sf, 8000);
    CHECK(is_fixed(p) && !sf.searches && !sf.unsupported);
  }

  /* Processes that end while they are searched say nothing about the
     engine. (Their memory goes first.) */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  for(i = 0; i < 6; i++) {
    p = born(100 + (int)i, 0, 0x1200000);
    stackfix_tick(&sf, g_now);
    CHECK(sf.search_pid == p->pid);
    p->unreadable = 1 << 30;
    g_now += 10;
    stackfix_tick(&sf, g_now);
    dies(p->pid);
    run(&sf, 200);
  }
  CHECK(!sf.searches && !sf.unsupported);
  p = born(110, 0, 0x1200000);
  run(&sf, 6000);
  CHECK(is_fixed(p));

  /* Nor when the code was seen once already: it could be there twice. */
  for(i = 1; i < 60; i++) {
    unsigned done;
    int k;

    fresh(&sf);
    stackfix_enable(&sf, 1);
    p = born(100, 0, 0x200000);
    p->twin = 0x700000;
    for(k = 0; k < (int)i; k++) {
      stackfix_tick(&sf, g_now);
      g_now += 10;
    }
    p->unreadable = 1 << 30;
    run(&sf, 50);
    dies(100);
    CHECK(!sf.found_offset);
    done = sf.unsupported;     /* 1 when it ended after both searches */
    CHECK(done <= (i > 40));
    p = born(101, 0, 0x200000);
    p->twin = 0x700000;
    run(&sf, 6000);
    CHECK(!g_writes && !sf.found_offset && sf.unsupported == done + 1);
  }

  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, SITE_403);
  p->unreadable = 1 << 30;
  run(&sf, 120000);
  CHECK(sf.failed == 1 && !g_writes);
  g_reads = 0;
  run(&sf, 60000);
  CHECK(!g_reads);

  /* The one being searched ends: another one takes over. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  born(100, 0, 0x1300000);
  p = born(101, 0, 0x1300000);
  stackfix_tick(&sf, g_now);
  CHECK(sf.search_pid == 100);
  p = &g_procs[1];
  dies(100);
  run(&sf, 3000);
  p = find(101);
  CHECK(is_fixed(p) && sf.fixed == 1);

  /* Off in the middle of a search. */
  fresh(&sf);
  stackfix_enable(&sf, 1);
  p = born(100, 0, 0x1300000);
  stackfix_tick(&sf, g_now);
  CHECK(sf.search_pid == 100);
  stackfix_enable(&sf, 0);
  run(&sf, 1000);
  CHECK(!sf.search_pid && !sf.count && !g_writes);
  stackfix_enable(&sf, 1);
  run(&sf, 3000);
  CHECK(is_fixed(p));
}

static void
test_many(void) {
  stackfix_t sf;
  int i;

  fresh(&sf);
  stackfix_enable(&sf, 1);
  for(i = 0; i < 40; i++) {
    born(100 + i, 0, SITE_403);
  }
  run(&sf, 1000);
  CHECK(sf.count == STACKFIX_MAX_PROCS && sf.fixed == STACKFIX_MAX_PROCS);
  for(i = 0; i < 20; i++) {
    dies(100 + i);
  }
  run(&sf, 1000);
  for(i = 0; i < g_count; i++) {
    CHECK(is_fixed(&g_procs[i]));
  }
}

/* Processes come and go, everything fails now and then, and it is switched
   on and off. When the failures stop, every process is as the switch says;
   op_write checks each write on the way. */
static void
test_random(void) {
  static const uint32_t sites[] = {
    SITE_403, 0x10c1e8e, 0x1265b91, 0x345678, 0
  };
  uint32_t site = sites[rnd(5)];
  stackfix_t sf;
  int i, pid = 100, steps = 200 + (int)rnd(400);

  fresh(&sf);
  while(steps--) {
    switch(rnd(12)) {
    case 0: case 1: case 2:
      if(g_count < 40) {
        fake_t *p = born(pid, rnd(4) ? rnd(300) : 0, site);

        p->unreadable = rnd(6) ? 0 : (int)rnd(12);
        p->unwritable = rnd(6) ? 0 : (int)rnd(12);
        pid = rnd(20) ? pid + 1 : pid;
        for(i = 0; i < g_count - 1; i++) {
          if(g_procs[i].pid == p->pid) {       /* the old one is gone */
            g_procs[i] = g_procs[--g_count];
            break;
          }
        }
      }
      break;
    case 3: case 4:
      if(g_count) {
        dies(g_procs[rnd((unsigned)g_count)].pid);
      }
      break;
    case 5:
      stackfix_enable(&sf, (int)rnd(3));
      break;
    case 6:
      g_list_fails = (int)rnd(3);
      break;
    case 7:
      if(g_count) {
        fake_t *p = &g_procs[rnd((unsigned)g_count)];

        p->unreadable = (int)rnd(5);
        p->unwritable = (int)rnd(5);
      }
      break;
    default:
      run(&sf, 1 + rnd(400));
    }
  }
  /* Quiet: what gave up on a process stays that way, so they start anew. */
  g_list_fails = 0;
  while(g_count) {
    dies(g_procs[0].pid);
  }
  run(&sf, 2000);
  CHECK(!sf.count && !sf.search_pid);
  for(i = 0; i < 6; i++) {
    born(5000 + i, rnd(300), site);
  }
  stackfix_enable(&sf, 1);
  run(&sf, 30000);
  for(i = 0; i < g_count; i++) {
    CHECK(site ? is_fixed(&g_procs[i]) : is_stock(&g_procs[i]));
  }
  stackfix_enable(&sf, 0);
  run(&sf, 5000);
  for(i = 0; i < g_count; i++) {
    CHECK(is_stock(&g_procs[i]));
  }
}

int
main(int argc, char **argv) {
  unsigned seed = argc > 1 ? (unsigned)strtoul(argv[1], NULL, 0) : 1;
  int rounds = argc > 2 ? atoi(argv[2]) : 200, i;

  g_seed = seed;
  test_code();
  test_table();
  test_other_code();
  test_every_engine();
  test_off_does_nothing();
  test_loading();
  test_already_fixed();
  test_mapped_anew();
  test_failures();
  test_off();
  test_start_times_move();
  test_little_work();
  test_pid_reuse();
  test_a_switch_waits_for_nothing();
  test_search();
  test_many();
  for(i = 0; i < rounds; i++) {
    g_seed = seed + (unsigned)i;
    test_random();
  }
  printf("stackfix: all tests passed (%d random rounds from seed %u)\n",
         rounds, seed);
  return 0;
}
