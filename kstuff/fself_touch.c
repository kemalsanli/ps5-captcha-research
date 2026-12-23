/* fself_touch: see fself_touch.h.

   Copyright (C) 2026 Kemal Sanlı
   SPDX-License-Identifier: MIT  */

#include "fself_touch.h"

#include <errno.h>
#include <unistd.h>

#include <sys/mman.h>
#include <sys/syscall.h>

#include <ps5/kernel.h>

#define PAGE                 0x4000
#define SIZE_LIMIT           (1ull << 30)
#define SYS_dynlib_load_prx_ 594

/* The kernel's list of a process's modules, as ps5-payload-sdk reads it. */
#define PROC_DYNLIB  0x3e8
#define OBJ_HANDLE   0x28
#define OBJ_MAPBASE  0x30
#define OBJ_MAPSIZE  0x38

static int
module_range(uint32_t handle, uint64_t *base, uint64_t *size) {
  intptr_t proc = kernel_get_proc(getpid());
  uint64_t obj = 0, h;
  int i;

  if(!proc || kernel_copyout(proc + PROC_DYNLIB, &obj, sizeof(obj))) {
    return -1;
  }
  for(i = 0; i < 1000; i++) {
    if(!obj || kernel_copyout((intptr_t)obj, &obj, sizeof(obj)) || !obj ||
       kernel_copyout((intptr_t)obj + OBJ_HANDLE, &h, sizeof(h))) {
      return -1;
    }
    if((uint32_t)h == handle) {
      return kernel_copyout((intptr_t)obj + OBJ_MAPBASE, base, 8) ||
        kernel_copyout((intptr_t)obj + OBJ_MAPSIZE, size, 8) ? -1 : 0;
    }
  }
  return -1;
}

int
fself_touch(uint32_t handle) {
  uint64_t base = 0, size = 0, page;
  int pid = getpid(), pages = 0;

  /* Numbers that make no sense: the list looks different on this firmware. */
  if(module_range(handle, &base, &size) || base % PAGE || !size ||
     size > SIZE_LIMIT) {
    return -1;
  }
  for(page = base; page < base + size; page += PAGE) {
    int prot, hidden, out = 0;

    errno = 0;
    prot = kernel_get_vmem_protection(pid, (intptr_t)page, PAGE);
    if(prot < 0 && errno != EFAULT) {
      return -1;               /* it could not be found out */
    }
    if(prot <= 0) {
      continue;                /* a hole between two segments */
    }
    /* Code is execute-only, and the kernel reads the "path" like any other
       reader: it has to be readable for a moment. (The SDK changes the whole
       mapping that the page is in, not only the page.) */
    hidden = !(prot & PROT_READ);
    if(hidden && kernel_set_vmem_protection(pid, (intptr_t)page, PAGE,
                                            prot | PROT_READ)) {
      return -1;
    }
    /* "Load the module whose path is this page." There is none, so the call
       fails. But to find that out, the kernel had to read the page, in the
       middle of a call during which kstuff answers for the check. */
    syscall(SYS_dynlib_load_prx_, (const char *)page, 0, &out, 0);
    if(hidden && kernel_set_vmem_protection(pid, (intptr_t)page, PAGE, prot)) {
      return -1;
    }
    pages++;
  }
  return pages ? pages : -1;
}
