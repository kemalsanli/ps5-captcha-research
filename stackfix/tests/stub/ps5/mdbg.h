/* What stackfix_ps5.c uses of the SDK's <ps5/mdbg.h>, for test_ps5.c. */
#include <stddef.h>
#include <stdint.h>

int mdbg_copyout(int pid, intptr_t addr, void *buf, size_t len);
int mdbg_copyin(int pid, const void *buf, intptr_t addr, size_t len);
