/* Tests of src/stackfix_ps5.c: which processes it finds, how soon, and what
   it makes of memory that cannot be read. The console's functions are made
   up here (tests/stub has their headers): processes get their pids in
   order, starting again at the bottom, their start times move with the
   clock, and mdbg_copyout() reports success for memory that is not there.
   Both files are compiled with -Dgetpid=test_getpid.

   Copyright (C) 2026 Kemal Sanlı
   SPDX-License-Identifier: MIT  */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sys/sysctl.h>
#include <sys/user.h>

#include "../src/stackfix_ps5.h"

#define CHECK(x) do { if(!(x)) { \
    fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #x); \
    exit(1); } } while(0)

#define RECORD  (sizeof(struct kinfo_proc) + 904)  /* longer than the struct */
#define PID_MAX 99999
#define BASE    0x800000000ll
#define SITE    0x12c39cell

typedef struct proc {
  int pid;
  const char *name;
  int64_t start;               /* uptime, in microseconds */
  int64_t named_ms;            /* until then it has its parent's name */
} proc_t;

static proc_t g_procs[256];
static int g_count, g_last_pid, g_self;
static int64_t g_now;          /* uptime, in milliseconds */
static int64_t g_boot;         /* what the clock said at boot */
static int g_sysctl_fails, g_names, g_sysctls;
static int g_set_after;        /* the clock is set after so many calls */
static int g_fail_after;       /* the call after so many calls fails */
static int g_newest_first;     /* the order of the listing */
static uint32_t g_fw = 0x04030000;

static proc_t *
find(int pid) {
  int i;

  for(i = 0; i < g_count; i++) {
    if(g_procs[i].pid == pid) {
      return &g_procs[i];
    }
  }
  return NULL;
}

static int
born_with(int pid, const char *name) {
  proc_t *p = &g_procs[g_count++];
  static int64_t us;           /* no two start at the same time */

  CHECK(g_count < 256);
  p->pid = pid;
  p->name = name;
  p->start = us = g_now * 1000 > us ? g_now * 1000 : us + 1;
  p->named_ms = g_now + 20;
  return pid;
}

static int
born(const char *name) {
  do {
    g_last_pid = g_last_pid >= PID_MAX ? 100 : g_last_pid + 1;
  } while(find(g_last_pid));
  return born_with(g_last_pid, name);
}

static void
dies(int pid) {
  proc_t *p = find(pid);

  CHECK(p);
  *p = g_procs[--g_count];
}

pid_t
getpid(void) {
  return g_self;
}

int
sceKernelGetProcessName(int pid, char *name) {
  proc_t *p = find(pid);

  g_names++;
  if(!p) {
    return -1;
  }
  strcpy(name, g_now < p->named_ms ? "SceShellCore" : p->name);
  return 0;
}

static void
record(const proc_t *p, void *out) {
  struct kinfo_proc kp;

  memset(&kp, 0, sizeof(kp));
  kp.ki_structsize = (int)RECORD;
  kp.ki_pid = p->pid;
  kp.ki_start.tv_sec = (time_t)((p->start + g_boot) / 1000000);
  kp.ki_start.tv_usec = (int)((p->start + g_boot) % 1000000);
  memset(out, 0xee, RECORD);
  memcpy(out, &kp, sizeof(kp));
}

int
sysctl(const int *mib, unsigned n, void *old, size_t *oldlen,
       const void *new_, size_t newlen) {
  size_t need = (size_t)g_count * RECORD;
  proc_t *p;
  int i;

  CHECK(!new_ && !newlen && mib[0] == CTL_KERN && mib[1] == KERN_PROC);
  g_sysctls++;
  if(g_sysctl_fails) {
    g_sysctl_fails--;
    return -1;
  }
  if(g_fail_after && !--g_fail_after) {
    return -1;
  }
  if(g_set_after && !--g_set_after) {
    g_boot += 3600ll * 1000000;
  }
  if(n == 4) {
    CHECK(mib[2] == KERN_PROC_PID && *oldlen >= RECORD);
    if(!(p=find(mib[3]))) {
      *oldlen = 0;
      return 0;
    }
    record(p, old);
    *oldlen = RECORD;
    return 0;
  }
  CHECK(n == 3 && mib[2] == KERN_PROC_PROC);
  if(old) {
    if(*oldlen < need) {
      errno = ENOMEM;
      return -1;
    }
    for(i = 0; i < g_count; i++) {
      record(&g_procs[g_newest_first ? g_count - 1 - i : i],
             (char *)old + (size_t)i * RECORD);
    }
  }
  *oldlen = need;
  return 0;
}

uint32_t
kernel_get_fw_version(void) {
  return g_fw;
}

/* The record of a process is at 0x1000 times its place in the table. The
   SDK remembers the place it found first. */
const off_t KERNEL_OFFSET_PROC_P_PID = 0xbc;
static struct { int pid; intptr_t proc; } g_cache[1000];
static int g_cached;

intptr_t
kernel_get_proc(int pid) {
  int i;

  for(i = 0; i < g_cached; i++) {
    if(g_cache[i].pid == pid) {
      return g_cache[i].proc;
    }
  }
  if(!find(pid)) {
    return 0;
  }
  CHECK(g_cached < 1000);
  g_cache[g_cached].pid = pid;
  return g_cache[g_cached++].proc = (find(pid) - g_procs + 1) * 0x1000;
}

int32_t
kernel_copyout(intptr_t kaddr, void *uaddr, size_t len) {
  int i = (int)(kaddr / 0x1000) - 1;

  CHECK(kaddr % 0x1000 == KERNEL_OFFSET_PROC_P_PID && len == sizeof(int));
  CHECK(i >= 0);
  if(i >= g_count) {
    return -1;
  }
  memcpy(uaddr, &g_procs[i].pid, len);
  return 0;
}

int
kernel_dynlib_handle(int pid, const char *name, uint32_t *handle) {
  CHECK(!strcmp(name, "libSceNKWebKit.sprx"));
  CHECK(find(pid) == &g_procs[kernel_get_proc(pid) / 0x1000 - 1]);
  if(!find(pid)) {
    return -1;
  }
  *handle = 7;
  return 0;
}

intptr_t
kernel_dynlib_mapbase_addr(int pid, uint32_t handle) {
  CHECK(handle == 7);
  return find(pid) ? (intptr_t)BASE : 0;
}

/* Memory is readable for g_readable bytes from BASE and holds 0xa5 or 0x5a
   everywhere, whichever g_fill says. */
static size_t g_readable;
static unsigned char g_fill;
static int g_refuses;

int
mdbg_copyout(int pid, intptr_t addr, void *buf, size_t len) {
  size_t off = (size_t)(addr - (intptr_t)BASE);

  CHECK(find(pid));
  if(g_refuses) {
    return -1;
  }
  if(off < g_readable) {
    memset(buf, g_fill, len < g_readable - off ? len : g_readable - off);
  }
  return 0;                    /* whatever was copied */
}

int
mdbg_copyin(int pid, const void *buf, intptr_t addr, size_t len) {
  (void)buf;
  (void)addr;
  (void)len;
  return find(pid) ? 0 : -1;
}


static stackfix_ps5_t g_ps5;
static const stackfix_ops_t *g_ops;

static void
fresh(void) {
  int i;

  g_count = 0;
  g_now += 100000;
  g_boot = 1797900000ll * 1000000;
  g_last_pid = 99;
  g_sysctl_fails = g_set_after = g_fail_after = 0;
  for(i = 0; i < 40; i++) {
    born("SceSomething");
  }
  g_self = born("payload.elf");
  g_now += 1000;
  g_ops = stackfix_ps5_init(&g_ps5);
}

static int
list(stackfix_proc_t *out) {
  return g_ops->list(g_ops->ctx, g_now, out, STACKFIX_MAX_PROCS);
}

/* The start it is listed with, or -1. */
static int
listed(int pid, int64_t *start) {
  stackfix_proc_t out[STACKFIX_MAX_PROCS];
  int n = list(out), i;

  CHECK(n >= 0);
  for(i = 0; i < n; i++) {
    CHECK(find(out[i].pid) &&
          !strcmp(find(out[i].pid)->name, STACKFIX_PROCESS));
    if(out[i].pid == pid) {
      if(start) {
        *start = out[i].start;
      }
      return 1;
    }
  }
  return 0;
}

static void
idle(int64_t ms) {
  int64_t end = g_now + ms;

  for(; g_now < end; g_now += STACKFIX_WATCH_MS) {
    listed(0, NULL);
  }
}

/* How long after its start a new web process is listed. */
static int64_t
new_page(int *pid) {
  int64_t since;

  g_now += 17;
  since = g_now;
  *pid = born(STACKFIX_PROCESS);
  while(!listed(*pid, NULL)) {
    g_now += STACKFIX_WATCH_MS;
    CHECK(g_now - since < 20000);
  }
  return g_now - since;
}

#define SOON 120               /* named after 20 ms, looked at every 100 */

static void
test_browsing(void) {
  int browser, page, next, i;

  fresh();
  idle(3000);
  browser = born("SceNKWebKitSomething");
  CHECK(new_page(&page) <= SOON);
  for(i = 0; i < 150; i++) {   /* page after page, each a new process */
    idle(1500);
    CHECK(new_page(&next) <= SOON);
    CHECK(listed(page, NULL));
    dies(page);
    CHECK(!listed(page, NULL) && listed(next, NULL));
    page = next;
  }
  /* The browser is closed, and opened again much later. */
  dies(page);
  dies(browser);
  idle(20000);
  born("SceNKWebKitSomething");
  CHECK(new_page(&page) <= SOON);
}

static void
test_pids_start_again(void) {
  int page, i;

  /* Old processes sit just below the top and all over the bottom. */
  fresh();
  born_with(330, "SceSomething");
  born_with(341, "SceSomething");
  g_last_pid = PID_MAX - 20;
  for(i = 0; i < 10; i++) {
    born("SceSomething");
  }
  g_now += 1000;
  idle(3000);
  CHECK(new_page(&page) <= SOON && page > PID_MAX - 20);
  dies(page);
  g_last_pid = PID_MAX;
  born_with(300, "short-lived");
  g_last_pid = 300;
  idle(11000);                 /* one full listing sees where the pids are */
  dies(300);
  for(i = 0; i < 100; i++) {
    CHECK(new_page(&page) <= SOON && page < 500);
    idle(300);
    dies(page);
  }
}

/* Other processes start right behind the page, before it has its name. */
static void
test_not_alone(void) {
  int64_t since;
  int page, i, k;

  fresh();
  idle(3000);
  for(k = 0; k < 20; k++) {
    idle(330);
    since = g_now;
    page = born(STACKFIX_PROCESS);
    for(i = 0; i < 20; i++) {
      born("SceSomething");
    }
    while(!listed(page, NULL)) {
      g_now += STACKFIX_WATCH_MS;
    }
    CHECK(g_now - since <= SOON);
    for(i = 0; i < 20; i++) {
      dies(page + 1 + i);
    }
  }
}

/* Pids that nobody saw: the full listing finds the page. */
static void
test_a_gap(void) {
  int page;

  fresh();
  idle(3000);
  g_last_pid += 500;
  CHECK(new_page(&page) <= 10000 + SOON);
  dies(page);
  CHECK(new_page(&page) <= SOON);
}

static void
test_clock_is_set(void) {
  int64_t before, after;
  int page, next, i;

  fresh();
  idle(3000);
  new_page(&page);
  CHECK(listed(page, &before));
  for(i = 0; i < 6; i++) {
    g_boot += (i % 2 ? -1 : 1) * 4680412000ll * (i + 1);
    idle(i % 3 ? 200 : 11500);
    CHECK(listed(page, &after) && after == before);
    CHECK(new_page(&next) <= SOON);
    dies(next);
  }
  /* The same pid again is told apart. */
  dies(page);
  g_now += 5;
  born_with(page, STACKFIX_PROCESS);
  idle(11500);
  CHECK(listed(page, &after) && after != before);
}

/* The clock is set, or a call fails, right in the middle of a look: at
   every place in it, in a full look and in a short one. */
static void
test_in_the_middle(void) {
  stackfix_proc_t out[STACKFIX_MAX_PROCS];
  int64_t start, again;
  int page, next, at, full, fails;

  for(fails = 0; fails < 2; fails++) {
    for(full = 0; full < 2; full++) {
      for(at = 1; at < 16; at++) {
        fresh();
        idle(3480);            /* long before the next full look */
        g_now += full ? 1000 : 0;
        page = born(STACKFIX_PROCESS);
        g_now += 25;
        CHECK(g_now - g_ps5.full_ms < 10000);
        CHECK((g_now - g_ps5.look_ms >= 500) == full);
        *(fails ? &g_fail_after : &g_set_after) = at;
        list(out);
        g_fail_after = g_set_after = 0;
        g_now += STACKFIX_WATCH_MS;
        CHECK(listed(page, &start));
        CHECK(new_page(&next) <= SOON);       /* it knows where to look */
        CHECK(start == (find(page)->start - find(g_self)->start));
        idle(11000);
        CHECK(listed(page, &again) && again == start);
      }
    }
  }
}

static void
test_listing_fails(void) {
  stackfix_proc_t out[STACKFIX_MAX_PROCS];
  int page;

  fresh();
  g_sysctl_fails = 3;
  CHECK(list(out) == -1);
  g_sysctl_fails = 0;
  CHECK(list(out) == 0);
  CHECK(new_page(&page) <= SOON);
  CHECK(listed(page, NULL));
  g_count = 0;                 /* a listing that says nothing */
  g_now += 5000;
  CHECK(list(out) == -1);
}

static void
test_looking_is_cheap(void) {
  int i, page;

  fresh();
  for(i = 0; i < 5; i++) {
    new_page(&page);
  }
  idle(2000);
  g_names = g_sysctls = 0;
  idle(20000);                 /* 200 looks, two of them full */
  CHECK(g_names <= 200 * (32 + 5) + 2 * 64);
  CHECK(g_sysctls <= 2 * 3);
}

/* Many processes start: the remembered size of the listing is too small. */
static void
test_a_longer_listing(void) {
  stackfix_proc_t out[STACKFIX_MAX_PROCS];
  int page, i;

  fresh();
  idle(3000);
  for(i = 0; i < 180; i++) {
    born("SceSomething");
  }
  page = born(STACKFIX_PROCESS);
  g_now += 700;                /* the next look is a full one */
  CHECK(list(out) == 1 && out[0].pid == page);
}

/* Two processes with the same start time, the page is the second. */
static void
test_at_once(void) {
  int first, page;

  fresh();
  idle(3000);
  first = born("SceSomething");
  page = born(STACKFIX_PROCESS);
  find(page)->start = find(first)->start;
  g_now += STACKFIX_WATCH_MS;
  CHECK(listed(page, NULL));
}

/* Processes that nobody sees, because they end between two looks, over a
   long time. */
static void
test_short_lived(void) {
  int page, i;

  fresh();
  idle(3000);
  for(i = 0; i < 30; i++) {
    born("SceSomething");
    dies(g_last_pid);
    idle(4000);
  }
  CHECK(new_page(&page) <= SOON);
}

/* The loop stood still, or the console slept: the next look is a full one,
   whatever happened to the pids in between. */
static void
test_a_long_pause(void) {
  int page, i;

  for(i = 0; i < 2; i++) {
    fresh();
    g_last_pid = 50000;
    born("SceSomething");
    idle(3000);
    g_last_pid = i ? 300 : g_last_pid + 3000;     /* 300: started again */
    g_now += 700;
    page = born(STACKFIX_PROCESS);
    g_now += 25;
    CHECK(listed(page, NULL));
    CHECK(new_page(&page) <= SOON);
  }
}

/* A name that comes late, but within half a second. */
static void
test_late_names(void) {
  int page, i;

  fresh();
  idle(3000);
  for(i = 0; i < 40; i++) {
    idle(100 * i);
    page = born(STACKFIX_PROCESS);
    find(page)->named_ms = g_now + 450;
    idle(400);
    CHECK(!listed(page, NULL));
    g_now += STACKFIX_WATCH_MS;
    CHECK(listed(page, NULL));
    dies(page);
  }
}

/* A page that has no name yet when the first look is taken, and another
   process after it. The listing may begin with either. */
static void
test_no_name_at_the_first_look(void) {
  int page, i;

  for(i = 0; i < 4; i++) {
    fresh();
    g_newest_first = i % 2;
    if(i >= 2) {               /* the first one after the pids started again */
      g_last_pid = 50000;
      born("SceSomething");
      idle(3000);
      g_last_pid = 300;
      g_now += 700;
    }
    page = born(STACKFIX_PROCESS);
    born("SceSomething");
    g_now += 5;
    CHECK(!listed(page, NULL));
    g_now += STACKFIX_WATCH_MS;
    CHECK(listed(page, NULL));
  }
  g_newest_first = 0;
}

static void
test_read(void) {
  static const size_t sizes[] = { 1, 7, 8, 72, 0x4000 + 71 };
  static unsigned char buf[0x5000];
  size_t i, k;
  int page, f;

  fresh();
  new_page(&page);
  for(f = 0; f < 3; f++) {
    g_fill = f == 0 ? 0xa5 : f == 1 ? 0x5a : 0x00;
    for(i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
      size_t len = sizes[i];

      g_readable = 0x10000;
      memset(buf, 1, sizeof(buf));
      CHECK(!g_ops->read(g_ops->ctx, page, BASE + 0x100, buf, len));
      for(k = 0; k < len; k++) {
        CHECK(buf[k] == g_fill);
      }
      CHECK(buf[len] == 1);
      /* Not mapped, or not all of it: the console says it worked. */
      g_readable = 0;
      CHECK(g_ops->read(g_ops->ctx, page, BASE + 0x100, buf, len));
      if(len > 8) {
        g_readable = 0x100 + len - 8;
        CHECK(g_ops->read(g_ops->ctx, page, BASE + 0x100, buf, len));
      }
    }
  }
  g_readable = 0x10000;
  g_refuses = 1;
  CHECK(g_ops->read(g_ops->ctx, page, BASE, buf, 72));
  g_refuses = 0;
}

static void
test_engine(void) {
  uint64_t base = 0;
  int page, other;

  fresh();
  g_cached = 0;
  new_page(&page);
  CHECK(!g_ops->engine(g_ops->ctx, page, &base) && base == BASE);
  CHECK(g_ops->engine(g_ops->ctx, page + 1, &base));

  /* The pid comes back elsewhere, and what the SDK remembers is another
     process: its modules are not looked at. */
  dies(page);
  other = born("SceSomething");
  born_with(page, STACKFIX_PROCESS);
  CHECK(kernel_get_proc(page) == kernel_get_proc(other));
  CHECK(g_ops->engine(g_ops->ctx, page, &base));
}

static void
test_needed(void) {
  static const struct { uint32_t fw; int needed; } fws[] = {
    { 0x01000000, 1 }, { 0x04030000, 1 }, { 0x05500000, 1 },
    { 0x06000000, 0 }, { 0x07610000, 0 }, { 0x10010000, 0 }
  };
  size_t i;

  for(i = 0; i < sizeof(fws) / sizeof(fws[0]); i++) {
    g_fw = fws[i].fw;
    CHECK(stackfix_ps5_needed() == fws[i].needed);
  }
}

int
main(void) {
  test_browsing();
  test_pids_start_again();
  test_not_alone();
  test_a_gap();
  test_clock_is_set();
  test_in_the_middle();
  test_listing_fails();
  test_looking_is_cheap();
  test_at_once();
  test_short_lived();
  test_a_long_pause();
  test_a_longer_listing();
  test_late_names();
  test_no_name_at_the_first_look();
  test_read();
  test_engine();
  test_needed();
  printf("stackfix_ps5: all tests passed\n");
  return 0;
}
