/* How a payload with several threads runs stackfix beside its own work.

   The one rule: the SDK's kernel access (which dlopen() and dlsym() use as
   well) must never run in two threads at once. One mutex around both is
   enough, here g_sdk.

   Copyright (C) 2026 Kemal Sanlı
   SPDX-License-Identifier: MIT  */

#include <dlfcn.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include <ps5/klog.h>

#include "stackfix.h"
#include "stackfix_ps5.h"

static pthread_mutex_t g_sdk = PTHREAD_MUTEX_INITIALIZER;
static stackfix_t g_fix;
static stackfix_ps5_t g_ps5;

static int64_t
now_ms(void) {
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void *
fix_main(void *arg) {
  (void)arg;
  for(;;) {
    int wait;

    pthread_mutex_lock(&g_sdk);
    wait = stackfix_tick(&g_fix, now_ms());
    pthread_mutex_unlock(&g_sdk);
    usleep(1000 * (useconds_t)wait);
  }
  return NULL;
}

/* Every dlopen() and dlsym() of the payload goes through here. */
static void *
load(const char *library, const char *symbol) {
  void *handle, *address = NULL;

  pthread_mutex_lock(&g_sdk);
  if((handle=dlopen(library, RTLD_LAZY))) {
    address = dlsym(handle, symbol);
  }
  pthread_mutex_unlock(&g_sdk);
  return address;
}

/* Call it from anywhere, as often as you like: a switch in your menu. */
static void
browser_fix(int on) {
  pthread_mutex_lock(&g_sdk);
  stackfix_enable(&g_fix, on);
  pthread_mutex_unlock(&g_sdk);
}

int
main(void) {
  pthread_attr_t attr;
  pthread_t thread;

  if(stackfix_ps5_needed()) {
    stackfix_init(&g_fix, stackfix_ps5_init(&g_ps5));
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);   /* the default is small */
    if(!pthread_create(&thread, &attr, fix_main, NULL)) {
      browser_fix(1);
    }
    pthread_attr_destroy(&attr);
  }

  /* The rest of the payload. */
  klog_printf("[example] sceNetCtlInit is at %p\n",
              load("libSceNetCtl.sprx", "sceNetCtlInit"));
  for(;;) {
    pause();
  }
}
