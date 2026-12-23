/* The console's sysctl() as far as stackfix_ps5.c uses it, for test_ps5.c. */
#include <stddef.h>

#define CTL_KERN       1
#define KERN_PROC      14
#define KERN_PROC_PID  1
#define KERN_PROC_PROC 8

int sysctl(const int *mib, unsigned n, void *old, size_t *oldlen,
           const void *new_, size_t newlen);
