/* stackfix: a resident payload that keeps the browser's Error.stack fixed.

   Send it once to turn it on: it stays in the background until the console
   restarts. Send it again to turn it off: the running one puts the shipped
   code back in the browser and exits.

   The two talk over a TCP port on the loopback address, which also makes
   sure that only one runs. Nothing is written to disk.

   Copyright (C) 2026 Kemal Sanlı
   SPDX-License-Identifier: MIT  */

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <fcntl.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <ps5/kernel.h>
#include <ps5/klog.h>

#include "stackfix.h"
#include "stackfix_ps5.h"

#define PORT 22118     /* the WebKit bug that changed the format is 221184 */
#define REOPEN_MS 1000 /* a socket that is broken for this long is opened anew */
#define ASK_MS    200  /* a caller that says nothing for this long is sent away */
#define BLIND     10   /* failed listings in a row, almost a second each */

typedef struct notify_request {
  char reserved[45];
  char message[3075];
} notify_request_t;

int sceKernelSendNotificationRequest(int device, notify_request_t *req,
                                     size_t size, int blocking);

static void
notify(const char *fmt, ...) {
  notify_request_t req;
  va_list ap;

  memset(&req, 0, sizeof(req));
  va_start(ap, fmt);
  vsnprintf(req.message, sizeof(req.message), fmt, ap);
  va_end(ap);
  klog_printf("[stackfix] %s\n", req.message);
  sceKernelSendNotificationRequest(0, &req, sizeof(req), 0);
}

static int64_t
now_ms(void) {
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static struct sockaddr_in
address(void) {
  struct sockaddr_in sa;

  memset(&sa, 0, sizeof(sa));
  sa.sin_family = AF_INET;
  sa.sin_port = htons(PORT);
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return sa;
}

/* Returns the listening socket, or -1 when the port is taken. It never waits:
   a caller can be gone again when it is asked for him. */
static int
be_the_only_one(void) {
  struct sockaddr_in sa = address();
  int fd = socket(AF_INET, SOCK_STREAM, 0), one = 1;

  if(fd < 0) {
    return -1;
  }
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  if(fcntl(fd, F_SETFL, O_NONBLOCK) ||
     bind(fd, (struct sockaddr *)&sa, sizeof(sa)) || listen(fd, 4)) {
    int saved = errno;

    close(fd);
    errno = saved;
    return -1;
  }
  return fd;
}

/* Asks the running one to stop. It answers "off" when the browser has its
   shipped code again. Returns 0 when it did, 1 when it has not after 10
   seconds, -1 when it cannot be asked or hangs up. */
static int
stop_the_other(void) {
  struct timeval tv = { 10, 0 };
  struct sockaddr_in sa = address();
  int fd = socket(AF_INET, SOCK_STREAM, 0), rc = -1;
  char answer[3];

  if(fd < 0) {
    return -1;
  }
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  if(!connect(fd, (struct sockaddr *)&sa, sizeof(sa)) &&
     send(fd, "off\n", 4, 0) == 4) {
    ssize_t n = recv(fd, answer, 3, MSG_WAITALL);

    if(n == 3 && !memcmp(answer, "off", 3)) {
      rc = 0;
    } else if(n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
      rc = 1;
    }
  }
  close(fd);
  return rc;
}

/* 1 when the connection asks to stop. The one that asks is on this console
   and sends it at once, in one piece; anything else may not hold up the
   watcher. */
static int
asked_to_stop(int fd) {
  struct pollfd p = { fd, POLLIN, 0 };
  char word[4];

  return poll(&p, 1, ASK_MS) > 0 &&
    recv(fd, word, sizeof(word), MSG_DONTWAIT) == (ssize_t)sizeof(word) &&
    !memcmp(word, "off\n", 4);
}

/* It is off. Tells the one that asked, and those that asked meanwhile. */
static void
say_off(int client, int server) {
  send(client, "off", 3, 0);
  close(client);
  while((client=accept(server, NULL, NULL)) >= 0) {
    if(asked_to_stop(client)) {
      send(client, "off", 3, 0);
    }
    close(client);
  }
  close(server);
}

static void
report(const stackfix_t *sf) {
  static unsigned fixed, refixed, unsupported, failed;
  static int blind;

  if(sf->fixed != fixed || sf->refixed != refixed ||
     sf->unsupported != unsupported || sf->failed != failed) {
    klog_printf("[stackfix] engine %s: %u fixed, %u again, %u unsupported, "
                "%u failed\n", sf->firmware ? sf->firmware : "unknown",
                sf->fixed, sf->refixed, sf->unsupported, sf->failed);
  }
  if(sf->unsupported && !unsupported) {
    notify("stackfix: this browser's code is not known, it was left alone");
  }
  if(sf->failed && !failed) {
    notify("stackfix: a page could not be changed, it was left alone");
  }
  if(sf->list_errors >= BLIND && !blind) {
    blind = 1;
    notify("stackfix: cannot see which programs run, so it does nothing");
  }
  fixed = sf->fixed;
  refixed = sf->refixed;
  unsupported = sf->unsupported;
  failed = sf->failed;
}

int
main(void) {
  static stackfix_ps5_t ps5;
  static stackfix_t sf;
  uint32_t fw = kernel_get_fw_version();
  int server, client = -1, ready, wait;
  int64_t next = 0;                    /* when to look at the browser again */
  int64_t broken = -1;                 /* since when the socket is */

  signal(SIGPIPE, SIG_IGN);
  if(!stackfix_ps5_needed()) {
    notify("stackfix: not needed, the browser of firmware %x.%02x already "
           "has the change", fw >> 24, (fw >> 16) & 0xff);
    return 0;
  }
  if((server=be_the_only_one()) < 0) {
    if(errno != EADDRINUSE) {
      notify("stackfix: cannot start (errno %d)", errno);
      return 1;
    }
    switch(stop_the_other()) {
    case 0:
      notify("stackfix is off");
      return 0;
    case 1:
      notify("stackfix: an open page still has the change. Close the "
             "browser, then it is off.");
      return 1;
    default:
      notify("stackfix: the running one did not answer");
      return 1;
    }
  }

  stackfix_init(&sf, stackfix_ps5_init(&ps5));
  stackfix_enable(&sf, 1);
  notify("stackfix " STACKFIX_VERSION " is on. Send it again to turn it off.");
  for(;;) {
    struct pollfd p = { server, POLLIN, 0 };
    int64_t now = now_ms();

    /* Callers do not make it look more often. */
    if(now >= next) {
      next = now + stackfix_tick(&sf, now);
      report(&sf);
      now = now_ms();
    }
    if(!sf.on && !sf.count) {
      break;
    }
    wait = next > now ? (int)(next - now) : 0;
    if(!sf.on) {
      usleep(1000 * (useconds_t)wait);
      continue;
    }
    if(server >= 0) {
      if(!(ready=poll(&p, 1, wait))) {
        broken = -1;
        continue;
      }
      if(ready > 0 && (client=accept(server, NULL, NULL)) >= 0) {
        broken = -1;
        if(asked_to_stop(client)) {
          stackfix_enable(&sf, 0);
          next = 0;
        } else {
          close(client);
          client = -1;
        }
        continue;
      }
    }
    /* That can be a caller who hung up already, or the socket is broken, as
       when rest mode takes the network away. Then poll() may return at once,
       every time. The browser is looked after all the same, and never without
       a pause. A socket that works is not given up, and one that is gone is
       opened again as soon as that works: whoever starts while there is none
       would be a second stackfix. */
    usleep(1000 * (useconds_t)wait);
    if(broken < 0) {
      broken = now_ms();
    } else if(server < 0 || now_ms() - broken >= REOPEN_MS) {
      broken = now_ms();
      if(server >= 0) {
        close(server);
      }
      if((server=be_the_only_one()) < 0 && errno == EADDRINUSE) {
        notify("stackfix: something else has its port now, so this one ends");
        return 0;
      }
    }
  }
  say_off(client, server);
  return 0;
}
