/* The made-up console around payload/main.c: one browser process whose code
   is a file, so that tests/test_payload.py can look at it, and sockets that
   can be taken away as rest mode does it.

   Copyright (C) 2026 Kemal Sanlı
   SPDX-License-Identifier: MIT  */

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>

#include "../src/stackfix.h"
#include "../src/stackfix_ps5.h"

#define CODE_AT 0x12c39ce

/* A file in the folder TEST_DIR. */
static const char *
in_dir(const char *name) {
  static char path[1024];

  snprintf(path, sizeof(path), "%s/%s", getenv("TEST_DIR"), name);
  return path;
}

static int
is_there(const char *name) {
  struct stat st;

  return !stat(in_dir(name), &st);
}

static void
count(const char *name) {
  int fd = open(in_dir(name), O_WRONLY | O_CREAT | O_APPEND, 0600);

  if(fd < 0 || write(fd, ".", 1) != 1) {
    abort();
  }
  close(fd);
}

uint32_t
kernel_get_fw_version(void) {
  return (uint32_t)strtoul(getenv("TEST_FW"), NULL, 16);
}

int
klog_printf(const char *fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  vprintf(fmt, ap);
  va_end(ap);
  return fflush(stdout);
}

/* What the TV would show goes to the output with a ">" in front. */
int
sceKernelSendNotificationRequest(int device, void *req, size_t size, int blocking) {
  if(device || size != 3120 || blocking) {
    abort();
  }
  printf("> %s\n", (const char *)req + 45);
  return fflush(stdout);
}

int
stackfix_ps5_needed(void) {
  return kernel_get_fw_version() < STACKFIX_FIXED_SINCE;
}

/* One page process, another one whenever its code is another file. */
static int
op_list(void *ctx, int64_t now, stackfix_proc_t *out, int max) {
  struct stat st;

  (void)ctx;
  (void)now;
  (void)max;
  count("ticks");
  if(is_there("no list")) {
    return -1;
  }
  if(stat(in_dir("code"), &st)) {
    return 0;
  }
  out[0].pid = 100;
  out[0].start = (int64_t)st.st_ino;
  return 1;
}

static int
op_engine(void *ctx, int pid, uint64_t *base) {
  (void)ctx;
  (void)pid;
  *base = 0;
  return 0;
}

static int
op_read(void *ctx, int pid, uint64_t addr, void *buf, size_t len) {
  int fd = open(in_dir("code"), O_RDONLY), rc = -1;

  (void)ctx;
  (void)pid;
  if(fd >= 0) {
    memset(buf, 0, len);
    rc = addr != CODE_AT || read(fd, buf, len) == (ssize_t)len ? 0 : -1;
    close(fd);
  }
  return rc;
}

static int
op_write(void *ctx, int pid, uint64_t addr, const void *buf, size_t len) {
  int fd, rc = -1;

  (void)ctx;
  (void)pid;
  if(!is_there("locked") && (fd=open(in_dir("code"), O_WRONLY)) >= 0) {
    rc = pwrite(fd, buf, len, (off_t)(addr - CODE_AT)) == (ssize_t)len ? 0 : -1;
    close(fd);
  }
  return rc;
}

const stackfix_ops_t *
stackfix_ps5_init(stackfix_ps5_t *ps5) {
  stackfix_ops_t ops = { op_list, op_engine, op_read, op_write, NULL };

  ps5->ops = ops;
  return &ps5->ops;
}

/* While the file "asleep" is there, there is no network, except for a copy
   that runs with TEST_AWAKE. A socket from before that is broken for good. */
static int broken = -1;

static int
asleep(void) {
  return is_there("asleep") && !getenv("TEST_AWAKE");
}

int
test_poll(struct pollfd *p, nfds_t n, int ms) {
  if(p->fd >= 0 && asleep()) {
    broken = p->fd;
  }
  if(p->fd >= 0 && p->fd == broken) {
    p->revents = POLLERR;
    return 1;
  }
  return poll(p, n, ms);
}

int
test_accept(int fd, struct sockaddr *sa, socklen_t *len) {
  int client;

  if(fd == broken) {
    errno = ECONNABORTED;
    return -1;
  }
  client = accept(fd, sa, len);
  if(client >= 0 && !unlink(in_dir("gone again"))) {
    close(client);             /* the caller hung up before it was answered */
    errno = ECONNABORTED;
    return -1;
  }
  return client;
}

/* The payload's port, moved to one that is free on this computer. */
static struct sockaddr_in
moved(const struct sockaddr *sa) {
  struct sockaddr_in in;

  memcpy(&in, sa, sizeof(in));
  if(ntohs(in.sin_port) != 22118 ||
     in.sin_addr.s_addr != htonl(INADDR_LOOPBACK)) {
    abort();
  }
  in.sin_port = htons((uint16_t)atoi(getenv("TEST_PORT")));
  return in;
}

int
test_bind(int fd, const struct sockaddr *sa, socklen_t len) {
  struct sockaddr_in in = moved(sa);

  return bind(fd, (struct sockaddr *)&in, len);
}

int
test_connect(int fd, const struct sockaddr *sa, socklen_t len) {
  struct sockaddr_in in = moved(sa);

  return connect(fd, (struct sockaddr *)&in, len);
}

int
test_socket(int domain, int type, int protocol) {
  int fd;

  if(asleep()) {
    errno = ENETDOWN;
    return -1;
  }
  if((fd=socket(domain, type, protocol)) == broken) {
    broken = -1;
  }
  return fd;
}
