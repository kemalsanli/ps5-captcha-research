/* fself_touch: brings a fake-signed module into memory while kstuff listens.

   kstuff answers for the console's signature check only during a few system
   calls. The pages of a module are checked later, one by one, when they are
   used for the first time, and then nobody answers: "self_pager_activate:
   sceSblAuthMgrAuthHeader returned unexpected error 46", and the process is
   gone. Call this right after loading, and every page has been checked.

   Copyright (C) 2026 Kemal Sanlı
   SPDX-License-Identifier: MIT  */

#ifndef FSELF_TOUCH_H
#define FSELF_TOUCH_H

#include <stdint.h>

/* handle is what sceKernelLoadStartModule() returned, in this process.
   Returns how many pages the kernel was asked to read, or -1 when the module
   was not found or its protection could not be changed and put back: do not
   call anything in it then.
   No other thread may use the SDK's kernel functions meanwhile.
   A page that happens to begin with the path of a module loads that module. */
int fself_touch(uint32_t handle);

#endif
