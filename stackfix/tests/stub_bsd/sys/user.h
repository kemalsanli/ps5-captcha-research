/* The fields of the console's process record that stackfix_ps5.c reads, for
   test_ps5.c. */
#include <sys/time.h>

struct kinfo_proc {
  int ki_structsize;
  int ki_pid;
  struct timeval ki_start;
  char rest[64];
};
