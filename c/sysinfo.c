#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

// Returns a 64-bit random integer from /dev/urandom, falling back to monotonic nanoseconds.
uint64_t bf_rand_u64(void) {
    uint64_t val = 0;
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t n = read(fd, &val, sizeof(val));
        close(fd);
        if (n == (ssize_t)sizeof(val)) {
            return val;
        }
    }
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return ((uint64_t)ts.tv_sec * 1000000000ULL) ^ (uint64_t)ts.tv_nsec;
    }
    return 0;
}

// Queries filesystem capacity for a NUL-terminated path.
// Writes [total_bytes, avail_bytes] into out[0..2]. Returns 0 on success, -1 on error.
int32_t bf_statvfs(const char *path, uint64_t *out, uint64_t out_len) {
    if (path == NULL || out == NULL || out_len < 2) {
        return -1;
    }
    struct statvfs st;
    if (statvfs(path, &st) != 0) {
        return -1;
    }
    uint64_t frsize = (uint64_t)st.f_frsize;
    if (frsize == 0) {
        frsize = (uint64_t)st.f_bsize;
    }
    out[0] = (uint64_t)st.f_blocks * frsize;
    out[1] = (uint64_t)st.f_bavail * frsize;
    return 0;
}

// Writes [cell_w_px, cell_h_px] into out[0..2]. Returns 0 on success, -1 if unavailable.
int32_t bf_cell_size(uint64_t *out, uint64_t out_len) {
    if (out == NULL || out_len < 2) {
        return -1;
    }
    const int fds[3] = { STDOUT_FILENO, STDERR_FILENO, STDIN_FILENO };
    for (int i = 0; i < 3; i++) {
        struct winsize ws;
        memset(&ws, 0, sizeof(ws));
        if (ioctl(fds[i], TIOCGWINSZ, &ws) == 0 &&
            ws.ws_col > 0 && ws.ws_row > 0 &&
            ws.ws_xpixel > 0 && ws.ws_ypixel > 0) {
            out[0] = (uint64_t)(ws.ws_xpixel / ws.ws_col);
            out[1] = (uint64_t)(ws.ws_ypixel / ws.ws_row);
            return (out[0] > 0 && out[1] > 0) ? 0 : -1;
        }
    }
    return -1;
}

// Writes [cols, rows] into out[0..2]. Returns 0 on success, -1 if unavailable.
int32_t bf_winsize(uint64_t *out, uint64_t out_len) {
    if (out == NULL || out_len < 2) {
        return -1;
    }
    const int fds[3] = { STDOUT_FILENO, STDERR_FILENO, STDIN_FILENO };
    for (int i = 0; i < 3; i++) {
        struct winsize ws;
        memset(&ws, 0, sizeof(ws));
        if (ioctl(fds[i], TIOCGWINSZ, &ws) == 0 &&
            ws.ws_col > 0 && ws.ws_row > 0) {
            out[0] = (uint64_t)ws.ws_col;
            out[1] = (uint64_t)ws.ws_row;
            return 0;
        }
    }
    return -1;
}

// Writes birth timestamp (or mtime fallback when use_mtime != 0) in unix seconds.
// Returns 0 on success, -1 if unavailable.
int32_t bf_stat_birth(const char *path, int32_t use_mtime, uint64_t *out, uint64_t out_len) {
    if (path == NULL || out == NULL || out_len < 1) {
        return -1;
    }
#ifdef STATX_BTIME
    if (!use_mtime) {
        struct statx stx;
        memset(&stx, 0, sizeof(stx));
        if (statx(AT_FDCWD, path, AT_SYMLINK_NOFOLLOW, STATX_BTIME, &stx) == 0 &&
            (stx.stx_mask & STATX_BTIME) && stx.stx_btime.tv_sec > 946684800) {
            out[0] = (uint64_t)stx.stx_btime.tv_sec;
            return 0;
        }
        return -1;
    }
#endif
    if (use_mtime) {
        struct stat st;
        if (stat(path, &st) == 0 && st.st_mtime > 946684800) {
            out[0] = (uint64_t)st.st_mtime;
            return 0;
        }
    }
    return -1;
}

uint64_t bf_unix_secs(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) == 0 && ts.tv_sec > 0) {
        return (uint64_t)ts.tv_sec;
    }
    return 0;
}

static int is_virt_iface(const char *name) {
    static const char *const prefixes[] = {
        "lo", "docker", "veth", "br-", "virbr", "tun", "tap", "wg",
        "tailscale", "zt", "vboxnet", "vmnet", "podman", "cni",
        "flannel", "kube", "lxc", "lxdbr", NULL
    };
    if (strcmp(name, "lo") == 0) {
        return 1;
    }
    for (int i = 1; prefixes[i] != NULL; i++) {
        size_t plen = strlen(prefixes[i]);
        if (strncmp(name, prefixes[i], plen) == 0) {
            return 1;
        }
    }
    return 0;
}

// Writes primary LAN IPv4 address string into buf[0..buf_len].
// Returns length written, or -1 if none found.
int32_t bf_local_ipv4(const char *preferred_iface, uint8_t *buf, uint64_t buf_len) {
    if (buf == NULL || buf_len < 16) {
        return -1;
    }
    struct ifaddrs *ifas = NULL;
    if (getifaddrs(&ifas) != 0 || ifas == NULL) {
        return -1;
    }
    char best[INET_ADDRSTRLEN];
    best[0] = '\0';
    char fallback[INET_ADDRSTRLEN];
    fallback[0] = '\0';

    for (struct ifaddrs *cur = ifas; cur != NULL; cur = cur->ifa_next) {
        if (cur->ifa_addr == NULL || cur->ifa_name == NULL) {
            continue;
        }
        if ((cur->ifa_flags & IFF_UP) == 0 || (cur->ifa_flags & IFF_LOOPBACK) != 0) {
            continue;
        }
        if (cur->ifa_addr->sa_family != AF_INET) {
            continue;
        }
        if (is_virt_iface(cur->ifa_name)) {
            continue;
        }
        struct sockaddr_in *sin = (struct sockaddr_in *)cur->ifa_addr;
        uint32_t addr = ntohl(sin->sin_addr.s_addr);
        if (addr == 0 || (addr >> 24) == 127 || (addr >> 16) == 0xA9FE) {
            continue;
        }
        char tmp[INET_ADDRSTRLEN];
        if (inet_ntop(AF_INET, &sin->sin_addr, tmp, sizeof(tmp)) == NULL) {
            continue;
        }
        if (preferred_iface != NULL && preferred_iface[0] != '\0' &&
            strcmp(cur->ifa_name, preferred_iface) == 0) {
            strncpy(best, tmp, sizeof(best) - 1);
            best[sizeof(best) - 1] = '\0';
            break;
        }
        if (fallback[0] == '\0') {
            strncpy(fallback, tmp, sizeof(fallback) - 1);
            fallback[sizeof(fallback) - 1] = '\0';
        }
    }
    freeifaddrs(ifas);

    const char *chosen = (best[0] != '\0') ? best : fallback;
    if (chosen[0] == '\0') {
        return -1;
    }
    size_t len = strlen(chosen);
    if (len >= buf_len) {
        return -1;
    }
    memcpy(buf, chosen, len);
    return (int32_t)len;
}

void bf_sleep_ms(uint64_t ms) {
    struct timespec req;
    req.tv_sec = (time_t)(ms / 1000);
    req.tv_nsec = (long)((ms % 1000) * 1000000ULL);
    while (nanosleep(&req, &req) == -1 && errno == EINTR) {
    }
}

static struct termios g_saved_term;
static volatile sig_atomic_t g_raw_active = 0;
static volatile sig_atomic_t g_sig_stop = 0;
static volatile sig_atomic_t g_sig_winch = 0;
static volatile sig_atomic_t g_sig_installed = 0;
static volatile sig_atomic_t g_restore_cursor = 0;
static volatile sig_atomic_t g_restore_decawm = 0;
static struct sigaction g_prev_int;
static struct sigaction g_prev_term;
static struct sigaction g_prev_hup;
static struct sigaction g_prev_pipe;
static struct sigaction g_prev_winch;

static void bf_term_sig_handler(int sig) {
    if (sig == SIGWINCH) {
        g_sig_winch = 1;
        return;
    }
    g_sig_stop = 1;
    if (g_raw_active) {
        tcsetattr(STDIN_FILENO, TCSANOW, &g_saved_term);
        g_raw_active = 0;
    }
    if (g_restore_cursor) {
        ssize_t r1 = write(STDOUT_FILENO, "\x1b[?25h", 6);
        (void)r1;
    }
    if (g_restore_decawm) {
        ssize_t r2 = write(STDOUT_FILENO, "\x1b[?7h", 5);
        (void)r2;
    }
}

void bf_term_signals_install(int32_t restore_cursor, int32_t restore_decawm) {
    g_sig_stop = 0;
    g_sig_winch = 0;
    g_restore_cursor = restore_cursor ? 1 : 0;
    g_restore_decawm = restore_decawm ? 1 : 0;
    if (g_sig_installed) {
        return;
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = bf_term_sig_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sigaction(SIGINT, &sa, &g_prev_int);
    sigaction(SIGTERM, &sa, &g_prev_term);
    sigaction(SIGHUP, &sa, &g_prev_hup);
    sigaction(SIGPIPE, &sa, &g_prev_pipe);
    sigaction(SIGWINCH, &sa, &g_prev_winch);
    g_sig_installed = 1;
}

int32_t bf_term_signals_poll(void) {
    int32_t mask = 0;
    if (g_sig_stop) mask |= 1;
    if (g_sig_winch) {
        mask |= 2;
        g_sig_winch = 0;
    }
    return mask;
}

void bf_term_signals_restore(void) {
    if (!g_sig_installed) {
        return;
    }
    sigaction(SIGINT, &g_prev_int, NULL);
    sigaction(SIGTERM, &g_prev_term, NULL);
    sigaction(SIGHUP, &g_prev_hup, NULL);
    sigaction(SIGPIPE, &g_prev_pipe, NULL);
    sigaction(SIGWINCH, &g_prev_winch, NULL);
    g_sig_installed = 0;
    g_restore_cursor = 0;
    g_restore_decawm = 0;
    g_sig_stop = 0;
    g_sig_winch = 0;
}

int32_t bf_raw_enter(void) {
    if (!isatty(STDIN_FILENO)) {
        return -1;
    }
    if (g_raw_active) {
        return 0;
    }
    if (tcgetattr(STDIN_FILENO, &g_saved_term) != 0) {
        return -1;
    }
    struct termios raw = g_saved_term;
    raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) {
        return -1;
    }
    g_raw_active = 1;
    return 0;
}

void bf_raw_exit(void) {
    if (g_raw_active) {
        tcsetattr(STDIN_FILENO, TCSANOW, &g_saved_term);
        g_raw_active = 0;
    }
}

// Polls stdin up to timeout_ms. Returns key byte (1..255), 0 on timeout, -2 on stop signal, -3 on SIGWINCH.
int32_t bf_poll_key(uint64_t timeout_ms) {
    if (g_sig_stop) return -2;
    if (g_sig_winch) {
        g_sig_winch = 0;
        return -3;
    }
    if (!isatty(STDIN_FILENO)) {
        bf_sleep_ms(timeout_ms);
        return 0;
    }
    struct pollfd pfd;
    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int tmo = (timeout_ms > 60000) ? 60000 : (int)timeout_ms;
    int rc = poll(&pfd, 1, tmo);
    if (rc < 0 && errno == EINTR) {
        if (g_sig_stop) return -2;
        if (g_sig_winch) {
            g_sig_winch = 0;
            return -3;
        }
        return 0;
    }
    if (rc > 0 && (pfd.revents & POLLIN)) {
        uint8_t ch = 0;
        ssize_t n = read(STDIN_FILENO, &ch, 1);
        if (n == 1) {
            return (int32_t)ch;
        }
    }
    return 0;
}

static uint64_t mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
}

static int drain_pipe_into(int fd, uint8_t *out, uint64_t out_cap, uint64_t *total) {
    uint8_t discard[4096];
    for (;;) {
        ssize_t n = 0;
        if (*total < out_cap) {
            n = read(fd, out + *total, (size_t)(out_cap - *total));
        } else {
            n = read(fd, discard, sizeof(discard));
        }
        if (n > 0) {
            if (*total < out_cap) {
                *total += (uint64_t)n;
            }
        } else if (n == 0) {
            return 1;
        } else if (errno == EINTR) {
            continue;
        } else {
            return 0;
        }
    }
}

// Runs a command whose arguments are NUL-delimited in argv_nul[0..argv_len] with a hard timeout.
// Captures up to out_cap bytes of stdout while draining any excess to avoid pipe deadlocks.
// Returns bytes captured (>=0) on exit 0, or -1 on error/timeout.
int32_t bf_run_cmd(const uint8_t *argv_nul, uint64_t argv_len, uint64_t timeout_ms, uint8_t *out, uint64_t out_cap) {
    if (argv_nul == NULL || argv_len == 0 || out == NULL || out_cap == 0) {
        return -1;
    }
    char *copy = (char *)malloc((size_t)argv_len + 1U);
    if (copy == NULL) {
        return -1;
    }
    memcpy(copy, argv_nul, (size_t)argv_len);
    copy[argv_len] = '\0';

    size_t argc = 0;
    size_t pos = 0;
    while (pos < (size_t)argv_len) {
        size_t slen = strlen(copy + pos);
        argc++;
        pos += slen + 1U;
    }
    if (argc == 0 || copy[0] == '\0') {
        free(copy);
        return -1;
    }
    char **argv = (char **)calloc(argc + 1U, sizeof(char *));
    if (argv == NULL) {
        free(copy);
        return -1;
    }
    size_t ai = 0;
    pos = 0;
    while (pos < (size_t)argv_len && ai < argc) {
        argv[ai++] = copy + pos;
        pos += strlen(copy + pos) + 1U;
    }
    argv[ai] = NULL;

    int pfd[2];
    if (pipe(pfd) != 0) {
        free(argv);
        free(copy);
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        free(argv);
        free(copy);
        return -1;
    }
    if (pid == 0) {
        setpgid(0, 0);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[0]);
        close(pfd[1]);
        execvp(argv[0], argv);
        _exit(127);
    }

    close(pfd[1]);
    free(argv);
    free(copy);

    int flags = fcntl(pfd[0], F_GETFL, 0);
    if (flags >= 0) {
        fcntl(pfd[0], F_SETFL, flags | O_NONBLOCK);
    }

    uint64_t deadline = mono_ms() + timeout_ms;
    uint64_t total = 0;
    int status = 0;
    int done = 0;
    int eof = 0;
    int timed_out = 0;

    while (!done) {
        uint64_t now = mono_ms();
        if (now >= deadline) {
            timed_out = 1;
            kill(-pid, SIGKILL);
            waitpid(pid, &status, 0);
            break;
        }
        int wait_ms = (int)(deadline - now);
        if (wait_ms > 20) wait_ms = 20;
        if (eof) {
            bf_sleep_ms(wait_ms > 5 ? 5U : (uint64_t)wait_ms);
        } else {
            struct pollfd rfd;
            rfd.fd = pfd[0];
            rfd.events = POLLIN;
            rfd.revents = 0;
            poll(&rfd, 1, wait_ms);
            if (drain_pipe_into(pfd[0], out, out_cap, &total)) {
                eof = 1;
            }
        }
        pid_t wr = waitpid(pid, &status, WNOHANG);
        if (wr == pid) {
            if (!eof) {
                (void)drain_pipe_into(pfd[0], out, out_cap, &total);
            }
            done = 1;
        }
    }

    close(pfd[0]);
    if (timed_out || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return -1;
    }
    return (int32_t)total;
}

static unsigned char bf_ascii_lower_ch(unsigned char c) {
    return (c >= 'A' && c <= 'Z') ? (unsigned char)(c + ('a' - 'A')) : c;
}

static int bf_ci_eq_n(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (bf_ascii_lower_ch((unsigned char)a[i]) != bf_ascii_lower_ch((unsigned char)b[i])) {
            return 0;
        }
    }
    return 1;
}

static size_t bf_trim_copy(const char *src, size_t len, char *dst, size_t dst_cap) {
    if (dst_cap == 0) return 0;
    size_t lo = 0;
    size_t hi = len;
    while (lo < hi && (src[lo] == ' ' || src[lo] == '\t' || src[lo] == '\r')) lo++;
    while (hi > lo && (src[hi - 1] == ' ' || src[hi - 1] == '\t' || src[hi - 1] == '\r')) hi--;
    size_t take = hi - lo;
    if (take >= dst_cap) take = dst_cap - 1U;
    if (take > 0) memcpy(dst, src + lo, take);
    dst[take] = '\0';
    return take;
}

static void bf_replace_all_str(char *buf, size_t cap, const char *needle, const char *repl) {
    size_t nlen = strlen(needle);
    size_t rlen = strlen(repl);
    if (nlen == 0 || cap == 0) return;
    char tmp[256];
    size_t di = 0;
    const char *p = buf;
    while (*p != '\0' && di + 1U < cap && di + 1U < sizeof(tmp)) {
        if (strncmp(p, needle, nlen) == 0) {
            size_t copy_n = rlen;
            if (di + copy_n >= sizeof(tmp)) copy_n = sizeof(tmp) - di - 1U;
            if (copy_n > 0) memcpy(tmp + di, repl, copy_n);
            di += copy_n;
            p += nlen;
        } else {
            tmp[di++] = *p++;
        }
    }
    tmp[di] = '\0';
    size_t out_n = di;
    if (out_n >= cap) out_n = cap - 1U;
    memcpy(buf, tmp, out_n);
    buf[out_n] = '\0';
}

// Single-pass mmap lookup for up to 32 NUL-delimited "VVVV:DDDD" pairs in pci.ids.
// Writes NUL-terminated result strings (empty if unresolved) into out[0..out_cap].
int32_t bf_pci_lookup_batch(
    const char *pci_ids_path,
    const uint8_t *pairs_nul,
    uint64_t pairs_len,
    uint8_t *out,
    uint64_t out_cap
) {
    if (!pci_ids_path || !pairs_nul || pairs_len == 0 || !out || out_cap == 0) {
        return -1;
    }
    char vendors[32][4];
    char devices[32][4];
    char results[32][160];
    uint32_t n_pairs = 0;

    uint64_t ppos = 0;
    while (ppos < pairs_len && n_pairs < 32U) {
        const uint8_t *start = pairs_nul + ppos;
        const uint8_t *nul = (const uint8_t *)memchr(start, 0, (size_t)(pairs_len - ppos));
        size_t slen = nul ? (size_t)(nul - start) : (size_t)(pairs_len - ppos);
        if (slen >= 9U && start[4] == ':') {
            memcpy(vendors[n_pairs], start, 4U);
            memcpy(devices[n_pairs], start + 5U, 4U);
            results[n_pairs][0] = '\0';
            n_pairs++;
        }
        if (!nul) break;
        ppos += (uint64_t)slen + 1ULL;
    }
    if (n_pairs == 0) {
        return 0;
    }

    int fd = open(pci_ids_path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size <= 0) {
        close(fd);
        return -1;
    }
    size_t fsz = (size_t)st.st_size;
    const char *mapped = (const char *)mmap(NULL, fsz, PROT_READ, MAP_PRIVATE, fd, 0);
    if (mapped == MAP_FAILED) {
        close(fd);
        return -1;
    }

    uint32_t unresolved_mask = (n_pairs == 32U) ? 0xFFFFFFFFU : ((1U << n_pairs) - 1U);
    uint32_t active_mask = 0;
    char cur_vendor[128];
    cur_vendor[0] = '\0';

    const char *cur = mapped;
    const char *end = mapped + fsz;
    while (cur < end && unresolved_mask != 0) {
        const char *nl = (const char *)memchr(cur, '\n', (size_t)(end - cur));
        size_t llen = nl ? (size_t)(nl - cur) : (size_t)(end - cur);
        if (llen > 0 && cur[0] != '#') {
            if (cur[0] != '\t') {
                active_mask = 0;
                if (llen >= 4U) {
                    for (uint32_t k = 0; k < n_pairs; k++) {
                        uint32_t bit = 1U << k;
                        if ((unresolved_mask & bit) && bf_ci_eq_n(cur, vendors[k], 4U)) {
                            active_mask |= bit;
                        }
                    }
                    if (active_mask != 0) {
                        bf_trim_copy(cur + 4U, llen - 4U, cur_vendor, sizeof(cur_vendor));
                        bf_replace_all_str(cur_vendor, sizeof(cur_vendor), " Corporation", "");
                        bf_replace_all_str(cur_vendor, sizeof(cur_vendor), "Advanced Micro Devices, Inc. [AMD/ATI]", "AMD");
                        bf_replace_all_str(cur_vendor, sizeof(cur_vendor), "Advanced Micro Devices, Inc. [AMD]", "AMD");
                        bf_trim_copy(cur_vendor, strlen(cur_vendor), cur_vendor, sizeof(cur_vendor));
                    }
                }
            } else if (active_mask != 0 && llen >= 5U && cur[1] != '\t') {
                for (uint32_t k = 0; k < n_pairs; k++) {
                    uint32_t bit = 1U << k;
                    if ((active_mask & bit) && bf_ci_eq_n(cur + 1U, devices[k], 4U)) {
                        char dev_raw[128];
                        size_t dlen = bf_trim_copy(cur + 5U, llen - 5U, dev_raw, sizeof(dev_raw));
                        char dev_clean[128];
                        const char *lb = (const char *)memchr(dev_raw, '[', dlen);
                        const char *rb = lb ? (const char *)memchr(lb + 1U, ']', dlen - (size_t)(lb + 1U - dev_raw)) : NULL;
                        if (lb && rb && rb > lb + 1U) {
                            bf_trim_copy(lb + 1U, (size_t)(rb - (lb + 1U)), dev_clean, sizeof(dev_clean));
                        } else {
                            bf_trim_copy(dev_raw, dlen, dev_clean, sizeof(dev_clean));
                        }
                        int wn = snprintf(results[k], sizeof(results[k]), "%s %s", cur_vendor, dev_clean);
                        if (wn < 0) results[k][0] = '\0';
                        unresolved_mask &= ~bit;
                        active_mask &= ~bit;
                    }
                }
            }
        }
        cur = nl ? (nl + 1U) : end;
    }

    munmap((void *)mapped, fsz);
    close(fd);

    uint64_t written = 0;
    for (uint32_t k = 0; k < n_pairs; k++) {
        size_t rlen = strlen(results[k]) + 1U;
        if (written + (uint64_t)rlen > out_cap) {
            return -1;
        }
        memcpy(out + written, results[k], rlen);
        written += (uint64_t)rlen;
    }
    return (int32_t)written;
}

static uint32_t bf_read_u32_le(const uint8_t *p) {
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8U)
        | ((uint32_t)p[2] << 16U)
        | ((uint32_t)p[3] << 24U);
}

static void bf_write_i32_le(uint8_t *p, int32_t v) {
    uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)(u & 0xFFU);
    p[1] = (uint8_t)((u >> 8U) & 0xFFU);
    p[2] = (uint8_t)((u >> 16U) & 0xFFU);
    p[3] = (uint8_t)((u >> 24U) & 0xFFU);
}

// Runs up to 16 commands concurrently under one shared deadline.
// Wire format IN:  u32 count, then count * (u32 argc, argc * (u32 len, bytes))
// Wire format OUT: count * (i32 status_len, bytes[max(0, status_len)])
int32_t bf_run_cmds_parallel(
    const uint8_t *batch_buf,
    uint64_t batch_len,
    uint64_t timeout_ms,
    uint8_t *out,
    uint64_t out_cap
) {
    if (!batch_buf || batch_len < 4ULL || !out || out_cap < 4ULL) return -1;
    uint32_t count = bf_read_u32_le(batch_buf);
    if (count == 0 || count > 16U) return -1;

    const uint64_t per_cap = 16384ULL;
    pid_t pids[16];
    int pfds_fd[16];
    uint8_t *bufs[16];
    uint64_t totals[16];
    int eof[16];
    int reaped[16];
    int statuses[16];
    for (uint32_t k = 0; k < 16U; k++) {
        pids[k] = -1;
        pfds_fd[k] = -1;
        bufs[k] = NULL;
        totals[k] = 0;
        eof[k] = 0;
        reaped[k] = 0;
        statuses[k] = -1;
    }

    uint64_t off = 4ULL;
    uint32_t spawned = 0;
    int parse_err = 0;

    for (uint32_t k = 0; k < count; k++) {
        if (off + 4ULL > batch_len) { parse_err = 1; break; }
        uint32_t argc = bf_read_u32_le(batch_buf + off);
        off += 4ULL;
        if (argc == 0 || argc > 64U) { parse_err = 1; break; }

        char **argv = (char **)calloc((size_t)argc + 1U, sizeof(char *));
        if (!argv) { parse_err = 1; break; }
        int arg_ok = 1;
        for (uint32_t a = 0; a < argc; a++) {
            if (off + 4ULL > batch_len) { arg_ok = 0; break; }
            uint32_t alen = bf_read_u32_le(batch_buf + off);
            off += 4ULL;
            if (off + (uint64_t)alen > batch_len) { arg_ok = 0; break; }
            char *s = (char *)malloc((size_t)alen + 1U);
            if (!s) { arg_ok = 0; break; }
            if (alen > 0) memcpy(s, batch_buf + off, (size_t)alen);
            s[alen] = '\0';
            argv[a] = s;
            off += (uint64_t)alen;
        }
        argv[argc] = NULL;

        if (!arg_ok || argv[0][0] == '\0') {
            for (uint32_t a = 0; a < argc; a++) free(argv[a]);
            free(argv);
            parse_err = 1;
            break;
        }

        bufs[k] = (uint8_t *)malloc((size_t)per_cap);
        int pfd[2] = { -1, -1 };
        if (!bufs[k] || pipe(pfd) != 0) {
            for (uint32_t a = 0; a < argc; a++) free(argv[a]);
            free(argv);
            eof[k] = 1;
            reaped[k] = 1;
            continue;
        }

        pid_t pid = fork();
        if (pid < 0) {
            close(pfd[0]);
            close(pfd[1]);
            for (uint32_t a = 0; a < argc; a++) free(argv[a]);
            free(argv);
            eof[k] = 1;
            reaped[k] = 1;
            continue;
        }
        if (pid == 0) {
            setpgid(0, 0);
            int devnull = open("/dev/null", O_RDWR);
            if (devnull >= 0) {
                dup2(devnull, STDIN_FILENO);
                dup2(devnull, STDERR_FILENO);
                close(devnull);
            }
            dup2(pfd[1], STDOUT_FILENO);
            close(pfd[0]);
            close(pfd[1]);
            execvp(argv[0], argv);
            _exit(127);
        }

        close(pfd[1]);
        for (uint32_t a = 0; a < argc; a++) free(argv[a]);
        free(argv);
        int fl = fcntl(pfd[0], F_GETFL, 0);
        if (fl >= 0) fcntl(pfd[0], F_SETFL, fl | O_NONBLOCK);
        pids[k] = pid;
        pfds_fd[k] = pfd[0];
        spawned++;
    }

    if (parse_err) {
        for (uint32_t k = 0; k < count; k++) {
            if (pids[k] > 0 && !reaped[k]) {
                kill(-pids[k], SIGKILL);
                int st = 0;
                waitpid(pids[k], &st, 0);
            }
            if (pfds_fd[k] >= 0) close(pfds_fd[k]);
            free(bufs[k]);
        }
        return -1;
    }

    uint64_t deadline = mono_ms() + timeout_ms;
    while (spawned > 0) {
        int remaining_unreaped = 0;
        int any_open_pipe = 0;
        struct pollfd pfds[16];
        for (uint32_t k = 0; k < count; k++) {
            if (!reaped[k]) remaining_unreaped++;
            if (!eof[k] && pfds_fd[k] >= 0) {
                pfds[k].fd = pfds_fd[k];
                pfds[k].events = POLLIN;
                pfds[k].revents = 0;
                any_open_pipe = 1;
            } else {
                pfds[k].fd = -1;
                pfds[k].events = 0;
                pfds[k].revents = 0;
            }
        }
        if (remaining_unreaped == 0) break;

        uint64_t now = mono_ms();
        if (now >= deadline) {
            for (uint32_t k = 0; k < count; k++) {
                if (!reaped[k] && pids[k] > 0) {
                    kill(-pids[k], SIGKILL);
                    int st = 0;
                    waitpid(pids[k], &st, 0);
                    reaped[k] = 1;
                    statuses[k] = -1;
                }
            }
            break;
        }

        int wait_ms = (int)(deadline - now);
        if (wait_ms > 20) wait_ms = 20;
        if (any_open_pipe) {
            poll(pfds, (nfds_t)count, wait_ms);
        } else {
            bf_sleep_ms(wait_ms > 3 ? 3U : (uint64_t)wait_ms);
        }

        for (uint32_t k = 0; k < count; k++) {
            if (!eof[k] && pfds_fd[k] >= 0) {
                if (drain_pipe_into(pfds_fd[k], bufs[k], per_cap, &totals[k])) {
                    eof[k] = 1;
                }
            }
            if (!reaped[k] && pids[k] > 0) {
                int st = 0;
                pid_t wr = waitpid(pids[k], &st, WNOHANG);
                if (wr == pids[k]) {
                    if (!eof[k] && pfds_fd[k] >= 0) {
                        (void)drain_pipe_into(pfds_fd[k], bufs[k], per_cap, &totals[k]);
                        eof[k] = 1;
                    }
                    reaped[k] = 1;
                    statuses[k] = (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? (int)totals[k] : -1;
                }
            }
        }
    }

    uint64_t wpos = 0;
    int pack_err = 0;
    for (uint32_t k = 0; k < count; k++) {
        int32_t slen = (reaped[k] && statuses[k] >= 0) ? (int32_t)statuses[k] : -1;
        uint64_t extra = (slen > 0) ? (uint64_t)slen : 0ULL;
        if (wpos + 4ULL + extra > out_cap) {
            pack_err = 1;
            break;
        }
        bf_write_i32_le(out + wpos, slen);
        wpos += 4ULL;
        if (extra > 0 && bufs[k] != NULL) {
            memcpy(out + wpos, bufs[k], (size_t)extra);
            wpos += extra;
        }
    }

    for (uint32_t k = 0; k < count; k++) {
        if (pfds_fd[k] >= 0) close(pfds_fd[k]);
        free(bufs[k]);
    }
    return pack_err ? -1 : (int32_t)wpos;
}

// Writes RGBA bytes into a POSIX shared memory object for Kitty t=s transfer.
// Does NOT unlink: the terminal opens and unlinks it upon receiving t=s.
int32_t bf_shm_write(const char *name, const uint8_t *data, uint64_t data_len) {
    if (!name || name[0] != '/' || !data || data_len == 0) return -1;
    int fd = shm_open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
    if (fd < 0) {
        fd = shm_open(name, O_CREAT | O_RDWR, 0600);
    }
    if (fd < 0) return -1;
    if (ftruncate(fd, (off_t)data_len) != 0) {
        close(fd);
        shm_unlink(name);
        return -1;
    }
    uint64_t off = 0;
    while (off < data_len) {
        ssize_t n = write(fd, data + off, (size_t)(data_len - off));
        if (n > 0) {
            off += (uint64_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            close(fd);
            shm_unlink(name);
            return -1;
        }
    }
    close(fd);
    return 0;
}

// Active terminal capability probe (XTVERSION + CSI 16 t + Kitty a=q + DA1 sentinel).
// Returns bytes read into out[0..out_cap] (>=0), or -1 if stdin/stdout are not TTYs.
int32_t bf_term_probe(uint64_t timeout_ms, uint8_t *out, uint64_t out_cap) {
    if (!out || out_cap == 0) return -1;
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) return -1;

    struct termios saved;
    if (tcgetattr(STDIN_FILENO, &saved) != 0) return -1;
    struct termios raw = saved;
    raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return -1;

    int fl = fcntl(STDIN_FILENO, F_GETFL, 0);
    int restore_fl = 0;
    if (fl >= 0 && (fl & O_NONBLOCK) == 0) {
        if (fcntl(STDIN_FILENO, F_SETFL, fl | O_NONBLOCK) == 0) {
            restore_fl = 1;
        }
    }

    // Drain stale input before emitting query burst.
    uint8_t drain[256];
    for (int d = 0; d < 4; d++) {
        ssize_t dn = read(STDIN_FILENO, drain, sizeof(drain));
        if (dn <= 0) break;
    }

    static const char query[] = "\x1b[>q\x1b[16t\x1b_Gi=31,s=1,v=1,a=q,t=d,f=24;AAAA\x1b\\\x1b[c";
    size_t qlen = sizeof(query) - 1U;
    size_t qoff = 0;
    while (qoff < qlen) {
        ssize_t wn = write(STDOUT_FILENO, query + qoff, qlen - qoff);
        if (wn > 0) {
            qoff += (size_t)wn;
        } else if (wn < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }

    uint64_t tmo = timeout_ms;
    if (tmo < 5ULL) tmo = 5ULL;
    if (tmo > 50ULL) tmo = 50ULL;
    uint64_t deadline = mono_ms() + tmo;
    uint64_t total = 0;
    int saw_da1 = 0;

    while (!saw_da1 && total + 1ULL < out_cap) {
        uint64_t now = mono_ms();
        if (now >= deadline) break;
        struct pollfd pfd;
        pfd.fd = STDIN_FILENO;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int wait_ms = (int)(deadline - now);
        if (wait_ms > 5) wait_ms = 5;
        int rc = poll(&pfd, 1, wait_ms);
        if (rc > 0 && (pfd.revents & POLLIN)) {
            for (;;) {
                if (total + 1ULL >= out_cap) break;
                ssize_t rn = read(STDIN_FILENO, out + total, (size_t)(out_cap - 1ULL - total));
                if (rn > 0) {
                    total += (uint64_t)rn;
                    out[total] = 0;
                } else {
                    break;
                }
            }
            // Check for DA1 sentinel: ESC [ ? ... c
            const char *s = (const char *)out;
            const char *q = strstr(s, "\x1b[?");
            if (q) {
                const char *r = q + 3;
                while (*r != '\0') {
                    if (*r == 'c') {
                        saw_da1 = 1;
                        break;
                    }
                    if ((*r >= '0' && *r <= '9') || *r == ';') {
                        r++;
                    } else {
                        break;
                    }
                }
            }
        }
    }

    if (restore_fl) {
        fcntl(STDIN_FILENO, F_SETFL, fl);
    }
    tcsetattr(STDIN_FILENO, TCSANOW, &saved);
    return (int32_t)total;
}

typedef struct {
    pid_t ffmpeg_pid;
    pid_t ffplay_pid;
    int fd;
    uint64_t frame_bytes;
} BfVideoPipe;

uint64_t bf_video_open(const char *path, uint64_t w, uint64_t h, uint64_t fps, int32_t with_sound) {
    if (!path || path[0] == '\0' || w == 0 || h == 0 || w > 1920ULL || h > 1080ULL) return 0;
    uint64_t eff_fps = (fps == 0 || fps > 60ULL) ? 15ULL : fps;
    char filter[128];
    int fn = snprintf(
        filter, sizeof(filter),
        "scale=%llu:%llu:flags=bilinear,fps=%llu",
        (unsigned long long)w, (unsigned long long)h, (unsigned long long)eff_fps
    );
    if (fn <= 0 || (size_t)fn >= sizeof(filter)) return 0;

    int pfd[2];
    if (pipe(pfd) != 0) return 0;

    pid_t fpid = fork();
    if (fpid < 0) {
        close(pfd[0]);
        close(pfd[1]);
        return 0;
    }
    if (fpid == 0) {
        setpgid(0, 0);
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[0]);
        close(pfd[1]);
        execlp(
            "ffmpeg", "ffmpeg", "-v", "error", "-i", path,
            "-f", "rawvideo", "-pix_fmt", "rgba", "-vf", filter,
            "pipe:1", (char *)NULL
        );
        _exit(127);
    }
    close(pfd[1]);

    pid_t apid = -1;
    if (with_sound != 0) {
        apid = fork();
        if (apid == 0) {
            setpgid(0, 0);
            int devnull = open("/dev/null", O_RDWR);
            if (devnull >= 0) {
                dup2(devnull, STDIN_FILENO);
                dup2(devnull, STDOUT_FILENO);
                dup2(devnull, STDERR_FILENO);
                close(devnull);
            }
            execlp("ffplay", "ffplay", "-nodisp", "-autoexit", "-loglevel", "quiet", path, (char *)NULL);
            _exit(127);
        }
    }

    BfVideoPipe *vp = (BfVideoPipe *)calloc(1, sizeof(BfVideoPipe));
    if (!vp) {
        close(pfd[0]);
        kill(-fpid, SIGKILL);
        int st = 0;
        waitpid(fpid, &st, 0);
        if (apid > 0) {
            kill(-apid, SIGKILL);
            waitpid(apid, &st, 0);
        }
        return 0;
    }
    vp->ffmpeg_pid = fpid;
    vp->ffplay_pid = apid;
    vp->fd = pfd[0];
    vp->frame_bytes = w * h * 4ULL;
    return (uint64_t)(uintptr_t)vp;
}

// Reads one complete RGBA frame. Returns 1 on full frame, 0 on EOF, -1 on error/stop signal.
int32_t bf_video_read_frame(uint64_t handle, uint8_t *dst, uint64_t dst_len) {
    if (handle == 0 || !dst) return -1;
    BfVideoPipe *vp = (BfVideoPipe *)(uintptr_t)handle;
    if (dst_len < vp->frame_bytes || vp->fd < 0) return -1;

    uint64_t got = 0;
    while (got < vp->frame_bytes) {
        if (g_sig_stop) return -1;
        ssize_t n = read(vp->fd, dst + got, (size_t)(vp->frame_bytes - got));
        if (n > 0) {
            got += (uint64_t)n;
        } else if (n == 0) {
            return (got == 0) ? 0 : -1;
        } else if (errno == EINTR) {
            continue;
        } else {
            return -1;
        }
    }
    return 1;
}

void bf_video_close(uint64_t handle) {
    if (handle == 0) return;
    BfVideoPipe *vp = (BfVideoPipe *)(uintptr_t)handle;
    if (vp->fd >= 0) {
        close(vp->fd);
        vp->fd = -1;
    }
    if (vp->ffmpeg_pid > 0) {
        kill(-vp->ffmpeg_pid, SIGTERM);
    }
    if (vp->ffplay_pid > 0) {
        kill(-vp->ffplay_pid, SIGTERM);
    }
    int fdone = (vp->ffmpeg_pid <= 0);
    int adone = (vp->ffplay_pid <= 0);
    for (int step = 0; step < 10 && (!fdone || !adone); step++) {
        int st = 0;
        if (!fdone && waitpid(vp->ffmpeg_pid, &st, WNOHANG) == vp->ffmpeg_pid) fdone = 1;
        if (!adone && waitpid(vp->ffplay_pid, &st, WNOHANG) == vp->ffplay_pid) adone = 1;
        if (!fdone || !adone) bf_sleep_ms(10U);
    }
    int st = 0;
    if (!fdone) {
        kill(-vp->ffmpeg_pid, SIGKILL);
        waitpid(vp->ffmpeg_pid, &st, 0);
    }
    if (!adone) {
        kill(-vp->ffplay_pid, SIGKILL);
        waitpid(vp->ffplay_pid, &st, 0);
    }
    free(vp);
}

// Writes controlling TTY device path (e.g. "/dev/pts/3") into buf[0..buf_len].
// Returns byte length written, or -1 if unavailable.
int32_t bf_tty_name(uint8_t *buf, uint64_t buf_len) {
    if (buf == NULL || buf_len < 2) {
        return -1;
    }
    const char *name = ttyname(STDOUT_FILENO);
    if (name == NULL) {
        name = ttyname(STDIN_FILENO);
    }
    if (name == NULL || name[0] == '\0') {
        return -1;
    }
    size_t len = strlen(name);
    if (len >= (size_t)buf_len) {
        return -1;
    }
    memcpy(buf, name, len);
    buf[len] = '\0';
    return (int32_t)len;
}
