/* What fself_touch.c uses of the SDK's <ps5/kernel.h>, for the test. */
#include <stddef.h>
#include <stdint.h>

intptr_t kernel_get_proc(int pid);
int32_t kernel_copyout(intptr_t kaddr, void *uaddr, size_t len);
int kernel_get_vmem_protection(int pid, intptr_t addr, size_t len);
int kernel_set_vmem_protection(int pid, intptr_t addr, size_t len, int prot);
