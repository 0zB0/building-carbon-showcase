#ifndef BC_WORKBENCH_FDS_H
#define BC_WORKBENCH_FDS_H
#include <errno.h>
#include <sys/syscall.h>
#include <unistd.h>

/* Linux syscall is available independently of the libc close_range wrapper.
 * Refuse to start the parser if descriptor isolation cannot be established. */
static inline int bc_workbench_close_fds(void) {
#ifdef SYS_close_range
    return syscall(SYS_close_range, 3u, ~0u, 0) == 0 ? 0 : -1;
#else
    errno = ENOSYS;
    return -1;
#endif
}
#endif
