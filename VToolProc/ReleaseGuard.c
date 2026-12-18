#include <string.h>
#include <unistd.h>
#include <sys/sysctl.h>
#include <sys/types.h>

/* Release: quit only when a debugger is already attached.
   ptrace(PT_DENY_ATTACH) is not used — on a sandboxed iOS app it can SIGKILL a normal launch. */
int vt_boot(void) {
#if defined(DEBUG)
    return 0;
#else
    struct kinfo_proc info;
    size_t size = sizeof(info);
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid() };
    memset(&info, 0, sizeof(info));
    if (sysctl(mib, 4, &info, &size, NULL, 0) == 0) {
        if ((info.kp_proc.p_flag & P_TRACED) != 0) {
            return 1;
        }
    }
    return 0;
#endif
}
