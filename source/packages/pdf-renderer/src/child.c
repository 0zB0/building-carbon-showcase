#define _POSIX_C_SOURCE 200809L
#include "bc/pdf_renderer.h"
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static BcStatus fail(BcError *e, BcStatus s, const char *code) {
    return bc_error(e, s, code, "", "Isolated PDF rendering failed");
}
BcStatus bc_pdf_renderer_isolation(BcError *e) {
    if (geteuid() == 0)
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_RENDERER_ROOT_FORBIDDEN");
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0))
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_RENDERER_NNP_REQUIRED");
    FILE *f = fopen("/proc/self/status", "re");
    char line[256];
    bool no_caps = false, seccomp = false, nnp = false;
    if (!f)
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_RENDERER_PROC_REQUIRED");
    while (fgets(line, sizeof(line), f)) {
        if (!strncmp(line, "CapEff:", 7)) {
            char *p = line + 7;
            while (*p == ' ' || *p == '\t')
                p++;
            no_caps = !strncmp(p, "0000000000000000", 16);
        }
        if (!strncmp(line, "NoNewPrivs:", 11)) {
            char *p = line + 11;
            while (*p == ' ' || *p == '\t')
                p++;
            nnp = *p == '1';
        }
        if (!strncmp(line, "Seccomp:", 8)) {
            char *p = line + 8;
            while (*p == ' ' || *p == '\t')
                p++;
            seccomp = *p == '2';
        }
    }
    fclose(f);
    struct statvfs fs;
    struct ifaddrs *interfaces = NULL;
    if (!no_caps || !nnp || !seccomp || statvfs("/", &fs) || !(fs.f_flag & ST_RDONLY) ||
        getifaddrs(&interfaces))
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_RENDERER_ISOLATION_REQUIRED");
    bool network_none = true;
    for (struct ifaddrs *p = interfaces; p; p = p->ifa_next)
        if (p->ifa_name && strcmp(p->ifa_name, "lo"))
            network_none = false;
    freeifaddrs(interfaces);
    struct stat st;
    if (!network_none || !stat("/run/access", &st) || !stat("/var/lib/carbon/artifacts", &st))
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_RENDERER_BOUNDARY_REQUIRED");
    return BC_OK;
}
BcStatus bc_pdf_chromium_version(char out[201], BcError *e) {
    out[0] = 0;
    int fd =
        open("/opt/carbon/metadata/chromium-version.txt", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 1 || st.st_size > 200) {
        if (fd >= 0)
            close(fd);
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_CHROMIUM_BUILD_UNAVAILABLE");
    }
    size_t used = 0;
    while (used < (size_t)st.st_size) {
        ssize_t n = read(fd, out + used, (size_t)st.st_size - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            close(fd);
            return fail(e, BC_STORAGE_FAILURE, "PDF_CHROMIUM_BUILD_UNAVAILABLE");
        }
        used += (size_t)n;
    }
    close(fd);
    while (used && (out[used - 1] == '\r' || out[used - 1] == '\n'))
        used--;
    out[used] = 0;
    for (size_t i = 0; i < used; i++)
        if ((unsigned char)out[i] < 32 || out[i] == '"' || out[i] == '\\')
            return fail(e, BC_INVALID_INPUT, "PDF_CHROMIUM_BUILD_INVALID");
    return used ? BC_OK : fail(e, BC_INVALID_INPUT, "PDF_CHROMIUM_BUILD_INVALID");
}
static double clock_now(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t))
        return -1;
    return (double)t.tv_sec + (double)t.tv_nsec / 1000000000.;
}
BcStatus bc_pdf_child(int dir, const char *id, atomic_bool *stop, BcError *e) {
    BcStatus status = bc_pdf_renderer_isolation(e);
    if (status != BC_OK)
        return status;
    if (strlen(id) != 32)
        return fail(e, BC_INVALID_INPUT, "PDF_JOB_ID_INVALID");
    int existing = openat(dir, "result.tmp.pdf", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (existing < 0)
        return fail(e, BC_STORAGE_FAILURE, "PDF_OUTPUT_PATH_UNAVAILABLE");
    close(existing);
    pid_t pid = fork();
    if (pid < 0)
        return fail(e, BC_STORAGE_FAILURE, "PDF_CHILD_UNAVAILABLE");
    if (pid == 0) {
        if (setpgid(0, 0) || prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0) || fchdir(dir))
            _exit(126);
        struct rlimit file_limit = {BC_PDF_RESULT_BYTES, BC_PDF_RESULT_BYTES}, cpu_limit = {110, 110},
                      core_limit = {0, 0};
        if (setrlimit(RLIMIT_FSIZE, &file_limit) || setrlimit(RLIMIT_CPU, &cpu_limit) ||
            setrlimit(RLIMIT_CORE, &core_limit))
            _exit(126);
        int sink = open("/dev/null", O_RDWR | O_CLOEXEC);
        if (sink < 0 || dup2(sink, 0) < 0 || dup2(sink, 1) < 0 || dup2(sink, 2) < 0)
            _exit(126);
        if (sink > 2)
            close(sink);
        char cwd[4096], url[4120];
        if (!getcwd(cwd, sizeof(cwd)))
            _exit(126);
        for (const char *p = cwd; *p; p++)
            if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
                  *p == '/' || *p == '-' || *p == '_'))
                _exit(126);
        int n = snprintf(url, sizeof(url), "file://%s/input.html", cwd);
        if (n < 0 || (size_t)n >= sizeof(url))
            _exit(126);
        char *const argv[] = {"/usr/bin/chromium-browser",
                              "--headless",
                              "--no-sandbox",
                              "--disable-setuid-sandbox",
                              "--disable-gpu",
                              "--disable-software-rasterizer",
                              "--disable-gpu-compositing",
                              "--no-zygote",
                              "--renderer-process-limit=1",
                              "--disable-dev-shm-usage",
                              "--no-first-run",
                              "--no-default-browser-check",
                              "--disable-extensions",
                              "--disable-background-networking",
                              "--disable-component-update",
                              "--disable-sync",
                              "--metrics-recording-only",
                              "--password-store=basic",
                              "--user-data-dir=/tmp/carbon-browser",
                              "--incognito",
                              "--no-pdf-header-footer",
                              "--print-to-pdf=result.tmp.pdf",
                              "--timeout=90000",
                              url,
                              NULL};
        char *const env[] = {"PATH=/usr/bin:/bin",
                             "HOME=/tmp",
                             "TMPDIR=/tmp",
                             "LANG=C.UTF-8",
                             "XDG_CACHE_HOME=/tmp/cache",
                             "XDG_CONFIG_HOME=/tmp/config",
                             NULL};
        execve(argv[0], argv, env);
        _exit(127);
    }
    (void)setpgid(pid, pid);
    double start = clock_now(), deadline = start + 115;
    bool cancelled = false;
    int child_status = 0;
    for (;;) {
        pid_t done = waitpid(pid, &child_status, WNOHANG);
        if (done == pid)
            break;
        if (done < 0 && errno != EINTR) {
            cancelled = true;
            break;
        }
        struct stat st;
        double now = clock_now();
        if ((stop && atomic_load(stop)) || !fstatat(dir, "cancel", &st, AT_SYMLINK_NOFOLLOW) || start < 0 ||
            now < 0 || now > deadline) {
            cancelled = true;
            break;
        }
        struct timespec pause = {.tv_nsec = 50000000};
        (void)nanosleep(&pause, NULL);
    }
    if (cancelled) {
        (void)kill(-pid, SIGKILL);
        while (waitpid(pid, &child_status, 0) < 0 && errno == EINTR) {
        }
        return fail(e, BC_CANCELLED, "PDF_CHILD_CANCELLED_OR_TIMEOUT");
    }
    /* Terminate any browser descendant left after its primary process exits. */
    (void)kill(-pid, SIGKILL);
    if (!WIFEXITED(child_status) || WEXITSTATUS(child_status) != 0)
        return fail(e, BC_CAPABILITY_UNAVAILABLE, "PDF_CHILD_FAILED");
    int fd = openat(dir, "result.tmp.pdf", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0)
        return fail(e, BC_STORAGE_FAILURE, "PDF_OUTPUT_MISSING");
    bool ok = fsync(fd) == 0;
    close(fd);
    return ok ? BC_OK : fail(e, BC_STORAGE_FAILURE, "PDF_OUTPUT_SYNC_FAILED");
}
