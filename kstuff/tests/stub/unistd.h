/* What fself_touch.c uses of <unistd.h>, for the test: syscall() has another
   type on every system. */
int getpid(void);
long syscall(int number, ...);
