// WebAssembly / Emscripten host layer (runtime/platform.h).
//
// Differences from Linux / Windows:
// - There is no fixed virtual address reservation (MAP_FIXED at 1 TB) and no hardware SIGSEGV handler to lazily back
//   guest pages. Instead, plat_reserve_guest() allocates a contiguous buffer for the guest window and stores its base
//   in g_wasm_guest_base (runtime/cpu.h). On wasm64 (MEMORY64=1) a full 4 GB window can be allocated; on wasm32 the
//   window can be capped via MHGU_WASM_GUEST_MB (default 1536 MB) if 4 GB linear memory is not available.
// - No mprotect / userfaultfd / GetWriteWatch write tracking is available in Wasm: plat_written_pages() returns -1,
//   telling the renderer to inspect texture/buffer contents itself (same fallback as Linux with MHGU_NO_WRITE_WATCH).
// - Must run inside a Web Worker with -pthread (SharedArrayBuffer + COOP/COEP headers) so blocking waits/sleeps
//   never stall the browser's main UI thread.
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/heap.h>
#endif

#include "../exitcode.h"
#include "../log.h"
#include "../platform.h"

// Runtime base of the guest address window (declared in runtime/cpu.h for __EMSCRIPTEN__).
uint64_t g_wasm_guest_base = 0;

static uint64_t g_lo, g_hi;
static uint8_t *g_guest_buf;
void (*plat_touch_hook)(uint64_t guest_addr, int write);

// ---- guest address space

bool plat_reserve_guest(uint64_t base, uint64_t size) {
    (void)base;
    if (g_guest_buf) return true;

    uint64_t alloc_size = size;
#if !defined(__wasm64__)
    // wasm32 shares a single <= 4 GB linear memory between stack, heap, code and the guest window.
    // Default to 1536 MB unless overridden with MHGU_WASM_GUEST_MB.
    uint64_t cap = 1536ull << 20;
    const char *env = getenv("MHGU_WASM_GUEST_MB");
    if (env && *env) {
        unsigned long mb = strtoul(env, NULL, 10);
        if (mb >= 256 && mb <= 3840) cap = (uint64_t)mb << 20;
    }
    if (alloc_size > cap) alloc_size = cap;
#endif

    void *p = NULL;
    if (posix_memalign(&p, 0x10000, (size_t)alloc_size) != 0 || !p) {
        fprintf(stderr, "[wasm] failed to allocate %llu MB for guest window\n",
                (unsigned long long)(alloc_size >> 20));
        return false;
    }
    memset(p, 0, (size_t)alloc_size);
    g_guest_buf = (uint8_t *)p;
    g_wasm_guest_base = (uint64_t)(uintptr_t)p;
    g_lo = g_wasm_guest_base;
    g_hi = g_wasm_guest_base + alloc_size;
    return true;
}

void plat_commit(uint64_t host_addr, uint64_t size) {
    // Entire allocated guest window is already backed in Wasm linear memory.
    (void)host_addr;
    (void)size;
}

int plat_protect(uint64_t host_addr, uint64_t size, int prot) {
    // Wasm linear memory has no per-page protection flags.
    (void)host_addr;
    (void)size;
    (void)prot;
    return 0;
}

bool plat_committed(uint64_t addr, uint64_t *end) {
    if (addr >= g_lo && addr < g_hi) {
        if (end) *end = g_hi;
        return true;
    }
    if (end) *end = addr;
    return false;
}

int plat_written_pages(uint64_t addr, uint64_t size, uint64_t *pages, int max, uint64_t *page) {
    (void)addr;
    (void)size;
    (void)pages;
    (void)max;
    if (page) *page = PLAT_PAGE;
    return -1; // no hardware write tracking
}

const char *plat_write_watch_mode(void) { return "none (wasm)"; }
uint64_t plat_write_watch_faults(void) { return 0; }

int64_t plat_pread_guest(int fd, void *dst, uint64_t n, int64_t off) {
    uint8_t *out = (uint8_t *)dst;
    uint64_t total = 0;
    while (total < n) {
        ssize_t r = pread(fd, out + total, (size_t)(n - total), (off_t)(off + (int64_t)total));
        if (r < 0) {
            if (errno == EINTR) continue;
            return total ? (int64_t)total : -1;
        }
        if (r == 0) break;
        total += (uint64_t)r;
    }
    return (int64_t)total;
}

// ---- time

bool plat_memory_status(uint64_t *ram, uint64_t *ram_free, uint64_t *commit_free) {
#ifdef __EMSCRIPTEN__
    uint64_t total = (uint64_t)emscripten_get_heap_size();
    uint64_t max_heap = (uint64_t)emscripten_get_heap_max();
    if (ram) *ram = max_heap;
    if (ram_free) *ram_free = max_heap > total ? max_heap - total : 0;
    if (commit_free) *commit_free = max_heap > total ? max_heap - total : 0;
    return true;
#else
    (void)ram;
    (void)ram_free;
    (void)commit_free;
    return false;
#endif
}

uint64_t plat_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

void plat_sleep_until_ns(uint64_t t) {
    for (;;) {
        uint64_t now = plat_now_ns();
        if (now >= t) return;
        uint64_t diff = t - now;
        struct timespec req = {
            .tv_sec = (time_t)(diff / 1000000000ull),
            .tv_nsec = (long)(diff % 1000000000ull),
        };
        if (nanosleep(&req, NULL) == 0) return;
        if (errno != EINTR) return;
    }
}

// ---- process / files

static bool g_standalone;

void plat_init(void) {
    // Ensure standard user/data directories exist in the virtual FS (OPFS/IDBFS mount points).
    mkdir("/mhgu", 0755);
    mkdir("/mhgu/data", 0755);
    mkdir("/mhgu/data/exefs", 0755);
    mkdir("/mhgu/data/romfs", 0755);
    mkdir("/mhgu/save", 0755);
    setenv("MHGU_DATA_DIR", "/mhgu/data", 0);
    setenv("MHGU_ROMFS_ANY", "1", 0);
}

bool plat_exe_path(char *buf, size_t size) {
    if (!buf || !size) return false;
    snprintf(buf, size, "/mhgu/mhgurecomp.wasm");
    return true;
}

unsigned long plat_process_id(void) { return 1; }
bool plat_wait_process(unsigned long pid) { (void)pid; return true; }

bool plat_lock_file(const char *path) {
    (void)path;
    return true; // single browser tab/worker instance for now
}

void plat_standalone(void) {
    g_standalone = true;
    (void)g_standalone;
}

bool plat_user_dir(char *buf, size_t size) {
    if (!buf || !size) return false;
    mkdir("/mhgu", 0755);
    snprintf(buf, size, "/mhgu");
    return true;
}

int plat_count_files(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    int count = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char sub[PATH_MAX];
        int n = snprintf(sub, sizeof sub, "%s/%s", dir, e->d_name);
        if (n < 0 || (size_t)n >= sizeof sub) continue;
        struct stat st;
        if (stat(sub, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) count += plat_count_files(sub);
        else if (S_ISREG(st.st_mode)) count++;
    }
    closedir(d);
    return count;
}

bool plat_list_dir(const char *dir, PlatListFn fn, void *arg) {
    DIR *d = opendir(dir);
    if (!d) return false;
    int dfd = dirfd(d);
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        struct stat st;
        int kind = PLAT_ENT_OTHER;
        uint64_t sz = 0;
        int64_t mtime = 0, ctime = 0;
        if (dfd >= 0 && fstatat(dfd, e->d_name, &st, 0) == 0) {
            if (S_ISREG(st.st_mode)) { kind = PLAT_ENT_FILE; sz = (uint64_t)st.st_size; }
            else if (S_ISDIR(st.st_mode)) kind = PLAT_ENT_DIR;
            mtime = (int64_t)st.st_mtime;
            ctime = (int64_t)st.st_ctime;
        }
        fn(e->d_name, kind, sz, mtime, ctime, arg);
    }
    closedir(d);
    return true;
}

bool plat_file_stamp(const char *path, uint64_t *size, int64_t *mtime, int64_t *change) {
    struct stat st;
    if (stat(path, &st) != 0) return false;
    if (size) *size = (uint64_t)st.st_size;
    if (mtime) *mtime = (int64_t)st.st_mtime;
    if (change) *change = (int64_t)st.st_ctime;
    return true;
}

bool plat_use_folder(const char *utf8, char *buf, size_t size) {
    if (!utf8 || !buf || !size) return false;
    mkdir(utf8, 0755);
    snprintf(buf, size, "%s", utf8);
    return true;
}

const char *plat_utf8_path(const char *path, char *buf, size_t size) {
    if (!buf || !size) return path;
    snprintf(buf, size, "%s", path ? path : "");
    return buf;
}

bool plat_plain_entry(const char *path, bool dir) {
    struct stat st;
    if (lstat(path, &st) != 0) return false;
    return dir ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode);
}

void plat_error_box(const char *msg) {
    fprintf(stderr, "[ERROR] %s\n", msg ? msg : "(null)");
#ifdef __EMSCRIPTEN__
    emscripten_log(EM_LOG_CONSOLE | EM_LOG_ERROR, "[MHGURecomp] %s", msg ? msg : "(null)");
#endif
}

void plat_fatal_notice(void) {
    plat_error_box("MHGURecomp stopped with a fatal error. Check the browser console for details.");
}

void plat_x11_display(void *display) { (void)display; }

// ---- diagnostics

const char *plat_symbol(uint64_t pc, uint64_t *offset) {
    (void)pc;
    if (offset) *offset = 0;
    return NULL;
}

void plat_print_backtrace(void) {
#ifdef __EMSCRIPTEN__
    char buf[4096];
    emscripten_get_callstack(EM_LOG_C_STACK | EM_LOG_JS_STACK, buf, sizeof buf);
    rt_log("%s\n", buf);
#endif
}

void plat_crash_handler_install(void) {
    // No POSIX signal crash handlers in Wasm.
}
