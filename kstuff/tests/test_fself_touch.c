/* Runs fself_touch() against a made-up kernel: a list of three modules, and
   one of them with code, data and a hole in between.

   Copyright (C) 2026 Kemal Sanlı
   SPDX-License-Identifier: MIT  */

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <unistd.h>

#include <ps5/kernel.h>

#include "../fself_touch.h"

#define PAGE  0x4000
#define PAGES 8
#define BASE  0x800000000ull

#define CHECK(x) do { \
    if(!(x)) { \
      fprintf(stderr, "line %d: %s\n", __LINE__, #x); \
      exit(1); \
    } \
  } while(0)

/* A module in the kernel's list: next, ..., handle, mapbase, mapsize. */
typedef struct obj {
  uint64_t next, path, unknown[3], handle, mapbase, mapsize;
} obj_t;

static obj_t g_obj[3];
static uint64_t g_head, g_proc[0x400 / 8];
static int g_fail_at, g_reads;

/* Protections: 1 read, 2 write, 4 execute, -1 not mapped. The last page is
   behind the module. */
static const int SHIPPED[PAGES] = { 4, 4, -1, 1, 3, 4, 5, 4 };
static int g_prot[PAGES], g_touched[PAGES], g_no_protection;

static int
page_of(uint64_t addr) {
  CHECK(addr >= BASE && addr < BASE + PAGES * PAGE && addr % PAGE == 0);
  return (int)((addr - BASE) / PAGE);
}

intptr_t
kernel_get_proc(int pid) {
  (void)pid;
  return (intptr_t)g_proc;
}

int32_t
kernel_copyout(intptr_t kaddr, void *uaddr, size_t len) {
  CHECK(kaddr != 0);
  if(++g_reads == g_fail_at) {
    return -1;
  }
  memcpy(uaddr, (const void *)kaddr, len);
  return 0;
}

int
kernel_get_vmem_protection(int pid, intptr_t addr, size_t len) {
  (void)pid;
  CHECK(len == PAGE);
  errno = g_prot[page_of((uint64_t)addr)] == -1 ? EFAULT : EIO;
  return g_prot[page_of((uint64_t)addr)] < 0 ? -1 :
    g_prot[page_of((uint64_t)addr)];
}

int
kernel_set_vmem_protection(int pid, intptr_t addr, size_t len, int prot) {
  (void)pid;
  CHECK(len == PAGE);
  if(g_no_protection && !--g_no_protection) {
    return -1;
  }
  g_prot[page_of((uint64_t)addr)] = prot;
  return 0;
}

/* The kernel can only take a readable page for a path. */
long
test_syscall(int number, ...) {
  va_list ap;
  int page;

  va_start(ap, number);
  page = page_of((uint64_t)va_arg(ap, const char *));
  va_end(ap);
  CHECK(number == 594);
  if(g_prot[page] > 0 && (g_prot[page] & 1)) {
    g_touched[page]++;
  }
  return -1;
}

static void
start(void) {
  memcpy(g_prot, SHIPPED, sizeof(g_prot));
  memset(g_touched, 0, sizeof(g_touched));
  g_reads = g_fail_at = g_no_protection = 0;
  g_proc[0x3e8 / 8] = (uint64_t)(uintptr_t)&g_head;
  g_head = (uint64_t)(uintptr_t)&g_obj[0];
  g_obj[0].next = (uint64_t)(uintptr_t)&g_obj[1];
  g_obj[1].next = (uint64_t)(uintptr_t)&g_obj[2];
  g_obj[0].handle = 1;
  g_obj[1].handle = 0x2a | (7ull << 32);     /* only 32 bits are the handle */
  g_obj[1].mapbase = BASE;
  g_obj[1].mapsize = (PAGES - 1) * PAGE - 100;
  g_obj[2].handle = 3;
}

int
main(void) {
  int i;

  start();
  CHECK(fself_touch(0x2a) == 6);
  for(i = 0; i < PAGES; i++) {
    CHECK(g_touched[i] == (SHIPPED[i] >= 0 && i < PAGES - 1));
  }
  CHECK(!memcmp(g_prot, SHIPPED, sizeof(g_prot)));

  start();                                   /* no such module */
  CHECK(fself_touch(99) == -1);

  start();                                   /* the kernel cannot be read */
  for(i = 1; i <= 7; i++) {      /* all its reads */
    g_reads = 0;
    g_fail_at = i;
    CHECK(fself_touch(0x2a) == -1);
  }

  start();                                   /* code stays unreadable */
  g_no_protection = 1;
  CHECK(fself_touch(0x2a) == -1);

  start();                                   /* it would stay readable */
  g_no_protection = 2;
  CHECK(fself_touch(0x2a) == -1);

  start();                                   /* a page nothing is known about */
  g_prot[3] = -2;
  CHECK(fself_touch(0x2a) == -1);

  start();                                   /* no list of modules */
  g_proc[0x3e8 / 8] = 0;
  CHECK(fself_touch(0x2a) == -1);

  start();                                   /* there is nothing at all */
  for(i = 0; i < PAGES; i++) {
    g_prot[i] = i % 2 ? -1 : 0;
  }
  CHECK(fself_touch(0x2a) == -1);
  for(i = 0; i < PAGES; i++) {
    CHECK(!g_touched[i]);
  }

  /* What another firmware may have in that place of its list. */
  start();
  g_obj[1].mapsize = 0xffffffff80001234ull;
  CHECK(fself_touch(0x2a) == -1);
  g_obj[1].mapsize = 0;
  CHECK(fself_touch(0x2a) == -1);
  start();
  g_obj[1].mapbase = BASE + 0x123;
  CHECK(fself_touch(0x2a) == -1);

  puts("test_fself_touch: fine");
  return 0;
}
