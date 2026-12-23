/* What stackfix_ps5.c uses of the SDK's <ps5/kernel.h>, for test_ps5.c. */
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

extern const off_t KERNEL_OFFSET_PROC_P_PID;

uint32_t kernel_get_fw_version(void);
int kernel_dynlib_handle(int pid, const char *name, uint32_t *handle);
intptr_t kernel_dynlib_mapbase_addr(int pid, uint32_t handle);
intptr_t kernel_get_proc(int pid);
int32_t kernel_copyout(intptr_t kaddr, void *uaddr, size_t len);
