// Minimal WebAssembly stubs for desktop-only subsystems excluded by wasm/wasm.mk
// (FFmpeg movies, ENet/ryusrv/LDN/Discord networking, native DLL engine modules,
// Vulkan/ImGui overlay when building without ImGui, and desktop-only SDL3 APIs).
#ifdef __EMSCRIPTEN__

#include <emscripten/em_asm.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../engine_module.h"
#include "../gamelib.h"
#include "../hle.h"
#include "../log.h"
#include "../net/discord.h"
#include "../net/net.h"
#include "../net/room.h"
#include "../net/roomsrv.h"
#include "../net/ryuldn.h"
#include "../net/ryusrv.h"
#include "../overlay.h"

// ---- Default empty gamelib tables when linking without generated game code (SKIP_GAMELIB=1)
__attribute__((weak)) const GameLibTables *mhgugame_tables(void) {
    static const uint32_t zero = 0;
    static const GameLibTables t = {
        .abi = GAMELIB_ABI,
        .id = GAMELIB_ID,
        .main_addrs = NULL,
        .sdk_addrs = NULL,
        .main_fns = NULL,
        .sdk_fns = NULL,
        .main_count = &zero,
        .sdk_count = &zero,
    };
    return &t;
}

// ---- runtime/net/discord.c
void discord_init(void) {}
void discord_set_activity(const DiscordActivity *a) { (void)a; }

// ---- runtime/net/room.c
void room_set_hooks(const RoomHooks *h) { (void)h; }
bool room_enabled(void) { return false; }
void room_set_self(const char *addr) { (void)addr; }
const char *room_server(void) { return ""; }
const char *room_nick(void) { return "Hunter"; }
bool room_hosting(void) { return false; }
bool room_connected(void) { return false; }
bool room_join(const char *server, const char *nick, const char *password, uint8_t fake_ip[4], char *err, int err_size) {
    (void)server; (void)nick; (void)password;
    if (fake_ip) memset(fake_ip, 0, 4);
    if (err && err_size > 0) snprintf(err, (size_t)err_size, "Multiplayer rooms are not available in Wasm yet");
    return false;
}
void room_leave(void) {}
bool room_enet_init(void) { return false; }
void room_own_ip(uint8_t ip[4]) { if (ip) memset(ip, 0, 4); }
void room_send_ldn(uint8_t type, const uint8_t local_ip[4], const uint8_t remote_ip[4], bool broadcast, const void *data, uint32_t len) {
    (void)type; (void)local_ip; (void)remote_ip; (void)broadcast; (void)data; (void)len;
}
void room_send_proxy(const uint8_t src_ip[4], uint16_t src_port, const uint8_t dst_ip[4], uint16_t dst_port, uint8_t proto, bool broadcast, const void *data, uint32_t len) {
    (void)src_ip; (void)src_port; (void)dst_ip; (void)dst_port; (void)proto; (void)broadcast; (void)data; (void)len;
}

// ---- runtime/net/roomsrv.c
bool roomsrv_start(int port, const char *name, const char *password, const char *host_nick, char *err, int err_size) {
    (void)port; (void)name; (void)password; (void)host_nick;
    if (err && err_size > 0) snprintf(err, (size_t)err_size, "Room server is not available in Wasm");
    return false;
}
void roomsrv_stop(void) {}
bool roomsrv_running(void) { return false; }

// ---- runtime/net/ldn.c (offline stubs)
void ldn_friends_start(void) {}
bool ldn_net_up(void) { return false; }
bool ldn_hosting(void) { return false; }
bool ldn_offline(void) { return true; }
bool ldn_crossplay(void) { return false; }
void ldn_log_state(void) {}
bool ldn_party(int *n, int *max, char *id, size_t size) {
    if (n) *n = 0;
    if (max) *max = 0;
    if (id && size) id[0] = 0;
    return false;
}
uint32_t ldn_own_ip(void) { return 0; }
uint32_t ldn_broadcast_ip(void) { return 0; }
void ldn_send(const VPacket *p, const void *data, uint32_t len) { (void)p; (void)data; (void)len; }
void ldn_send_aux(const void *buf, uint32_t len) { (void)buf; (void)len; }
bool ldn_join_code(const char *typed, const char *server) { (void)typed; (void)server; return false; }
uint32_t ldn_invite_take(void) { return 0; }
bool ldn_invite_current(uint32_t id) { (void)id; return false; }
void ldn_scan_invite_only(bool on) { (void)on; }
int ldn_scan_rows(void) { return 0; }
bool ldn_join_secret(char *out, size_t size) { (void)out; (void)size; return false; }
uint64_t ldn_account_id(void) { return 0; }
int ldn_friend_account_ids(uint64_t *out, int max) { (void)out; (void)max; return 0; }
int ldn_game_friends(uint64_t *ids, char (*names)[33], int max) { (void)ids; (void)names; (void)max; return 0; }
bool ldn_autokick(int slot, int reason, const char *name) { (void)slot; (void)reason; (void)name; return false; }
void ldn_autokick_tick(int ms) { (void)ms; }

// ---- runtime/net/ryuldn.c & ryusrv
void ryuldn_set_hooks(const void *h) { (void)h; }
bool ryuldn_enabled(void) { return false; }
bool ryuldn_connected(void) { return false; }
void ryuldn_leave(void) {}
void ryusrv_stop(void) {}
bool ryusrv_running(void) { return false; }

// ---- runtime/engine_module.c
const char *engine_modules_dir(void) { return "/mhgu/engine_modules"; }
void engine_modules_make_dir(void) {}
void engine_modules_init(const char *port_version) { (void)port_version; }
void engine_modules_shutdown(void) {}
int engine_modules_loaded(const char **names, int max) { (void)names; (void)max; return 0; }
void engine_modules_report(void) {}
bool engine_module_at(uint64_t pc) { (void)pc; return false; }

// ---- runtime/hle/movie.c (browser-native HTML5 <video> overlay for H.264/AAC MP4s)
#define WASM_MOVIE_EOS 4u
#define WASM_MOVIE_ERR 0x1000u
#define WASM_MOVIE_MAX_HANDLES 128
#define WASM_MOVIE_NIN 4
#define WASM_MOVIE_NOUT 4
#define WASM_MOVIE_W 960
#define WASM_MOVIE_H 540
#define WASM_BUF_OFFSET 0x00
#define WASM_BUF_SIZE 0x04
#define WASM_BUF_OWNS 0x10
#define WASM_BUF_CAPACITY 0x14
#define WASM_BUF_DATA 0x20
#define WASM_BUF_BYTES 0x24

static void *g_mv_handles[WASM_MOVIE_MAX_HANDLES];
static pthread_mutex_t g_mv_hlock = PTHREAD_MUTEX_INITIALIZER;

static uint32_t mv_handle_new(void *p) {
    pthread_mutex_lock(&g_mv_hlock);
    for (uint32_t i = 0; i < WASM_MOVIE_MAX_HANDLES; i++) {
        if (!g_mv_handles[i]) {
            g_mv_handles[i] = p;
            pthread_mutex_unlock(&g_mv_hlock);
            return i + 1;
        }
    }
    pthread_mutex_unlock(&g_mv_hlock);
    return 0;
}
static void *mv_handle_get(uint32_t h) {
    return h && h <= WASM_MOVIE_MAX_HANDLES ? g_mv_handles[h - 1] : NULL;
}
static void mv_handle_free(uint32_t h) {
    pthread_mutex_lock(&g_mv_hlock);
    if (h && h <= WASM_MOVIE_MAX_HANDLES) g_mv_handles[h - 1] = NULL;
    pthread_mutex_unlock(&g_mv_hlock);
}

static uint32_t mv_guest_str(const char *s) {
    static struct { char *s; uint32_t g; } tab[32];
    static int n;
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < n; i++) {
        if (!strcmp(tab[i].s, s)) { pthread_mutex_unlock(&lock); return tab[i].g; }
    }
    uint32_t g = hle_alloc((uint32_t)strlen(s) + 1);
    strcpy((char *)G2H(g), s);
    if (n < 32) { tab[n].s = strdup(s); tab[n].g = g; n++; }
    pthread_mutex_unlock(&lock);
    return g;
}

// Keep a tiny global pool matching runtime/hle/movie.c so buffers are reused across cutscenes.
static struct { uint32_t mem, size; } g_mv_pool[32];
static int g_mv_npool;
static pthread_mutex_t g_mv_pool_lock = PTHREAD_MUTEX_INITIALIZER;

static uint32_t mv_buf_get(uint32_t size) {
    pthread_mutex_lock(&g_mv_pool_lock);
    for (int i = 0; i < g_mv_npool; i++) {
        if (g_mv_pool[i].size == size) {
            uint32_t m = g_mv_pool[i].mem;
            g_mv_pool[i] = g_mv_pool[--g_mv_npool];
            pthread_mutex_unlock(&g_mv_pool_lock);
            return m;
        }
    }
    pthread_mutex_unlock(&g_mv_pool_lock);
    uint32_t m = hle_alloc(size);
    memset(G2H(m), 0, size);
    return m;
}
static void mv_buf_put(uint32_t mem, uint32_t size) {
    if (!mem || !size) return;
    pthread_mutex_lock(&g_mv_pool_lock);
    if (g_mv_npool < 32) {
        g_mv_pool[g_mv_npool].mem = mem;
        g_mv_pool[g_mv_npool].size = size;
        g_mv_npool++;
    }
    pthread_mutex_unlock(&g_mv_pool_lock);
}

// ---- JS bridge helpers
static void js_movie_play(const char *url) {
    MAIN_THREAD_EM_ASM({
        if (window.mhguMoviePlay) window.mhguMoviePlay(UTF8ToString($0));
    }, url);
}
static void js_movie_stop(void) {
    MAIN_THREAD_EM_ASM({
        if (window.mhguMovieStop) window.mhguMovieStop();
    });
}
static int js_movie_state(void) {
    return MAIN_THREAD_EM_ASM_INT({
        return window.mhguMovieState ? window.mhguMovieState() : 2;
    });
}
static int64_t js_movie_time_us(void) {
    int ms = MAIN_THREAD_EM_ASM_INT({
        return window.mhguMovieTimeMs ? window.mhguMovieTimeMs() : 0;
    });
    return (int64_t)ms * 1000;
}
static int64_t js_movie_duration_us(void) {
    int ms = MAIN_THREAD_EM_ASM_INT({
        return window.mhguMovieDurationMs ? window.mhguMovieDurationMs() : 120000;
    });
    return (int64_t)ms * 1000;
}

// ---- MediaData
typedef struct { char *key; char *sval; int64_t ival; bool is_str; } WasmMdEntry;
typedef struct { WasmMdEntry e[32]; int n; bool is_video; } WasmMediaData;

static WasmMediaData *mv_md(uint32_t guest) {
    uint32_t h = LD32(guest);
    WasmMediaData *m = mv_handle_get(h);
    if (!m) {
        m = calloc(1, sizeof *m);
        ST32(guest, mv_handle_new(m));
    }
    return m;
}
static void mv_md_clear(WasmMediaData *m) {
    for (int i = 0; i < m->n; i++) { free(m->e[i].key); free(m->e[i].sval); }
    m->n = 0;
    m->is_video = false;
}
static WasmMdEntry *mv_md_slot(WasmMediaData *m, const char *k) {
    for (int i = 0; i < m->n; i++) if (!strcmp(m->e[i].key, k)) return &m->e[i];
    if (m->n == 32) return NULL;
    WasmMdEntry *e = &m->e[m->n++];
    memset(e, 0, sizeof *e);
    e->key = strdup(k);
    return e;
}
static void mv_md_set_int(WasmMediaData *m, const char *k, int64_t v) {
    WasmMdEntry *e = mv_md_slot(m, k);
    if (e) { e->ival = v; e->is_str = false; }
}
static void mv_md_set_str(WasmMediaData *m, const char *k, const char *v) {
    WasmMdEntry *e = mv_md_slot(m, k);
    if (e) { free(e->sval); e->sval = strdup(v); e->is_str = true; }
}
static WasmMdEntry *mv_md_find(WasmMediaData *m, const char *k, bool str) {
    for (int i = 0; i < m->n; i++)
        if (m->e[i].is_str == str && !strcmp(m->e[i].key, k)) return &m->e[i];
    return NULL;
}

HLE_FUNC("_ZN5movie12SetAllocatorEPFPvjjS0_EPFvS0_S0_EPFS0_S0_jS0_ES0_", wasm_movie_set_allocator) { RET(0); }
HLE_FUNC("_ZN5movie11SetCoreMaskEy", wasm_movie_set_core_mask) { RET(0); }
HLE_FUNC("_ZN5movie9MediaDataC1Ev", wasm_movie_md_ctor) { ST32(ARG(0), mv_handle_new(calloc(1, sizeof(WasmMediaData)))); }
HLE_FUNC("_ZN5movie9MediaDataD1Ev", wasm_movie_md_dtor) {
    uint32_t h = LD32(ARG(0));
    WasmMediaData *m = mv_handle_get(h);
    if (m) { mv_md_clear(m); free(m); mv_handle_free(h); }
    ST32(ARG(0), 0);
}
HLE_FUNC("_ZN5movie9MediaData5ClearEv", wasm_movie_md_clear) { mv_md_clear(mv_md(ARG(0))); }
HLE_FUNC("_ZNK5movie9MediaData9FindInt32EPKcPi", wasm_movie_md_fi32) {
    WasmMdEntry *e = mv_md_find(mv_md(ARG(0)), gstr(ARG(1)), false);
    if (e && ARG(2)) ST32(ARG(2), (uint32_t)(int32_t)e->ival);
    RET(e != NULL);
}
HLE_FUNC("_ZNK5movie9MediaData9FindInt64EPKcPx", wasm_movie_md_fi64) {
    WasmMdEntry *e = mv_md_find(mv_md(ARG(0)), gstr(ARG(1)), false);
    if (e && ARG(2)) {
        ST32(ARG(2), (uint32_t)e->ival);
        ST32(ARG(2) + 4, (uint32_t)((uint64_t)e->ival >> 32));
    }
    RET(e != NULL);
}
HLE_FUNC("_ZNK5movie9MediaData10FindStringEPKcPS2_", wasm_movie_md_fstr) {
    WasmMdEntry *e = mv_md_find(mv_md(ARG(0)), gstr(ARG(1)), true);
    if (e && ARG(2)) ST32(ARG(2), mv_guest_str(e->sval));
    RET(e != NULL);
}
HLE_FUNC("_ZNK5movie9MediaData8FindRectEPKcPiS3_S3_S3_", wasm_movie_md_frect) {
    WasmMediaData *m = mv_md(ARG(0));
    const char *k = gstr(ARG(1));
    WasmMdEntry *w = mv_md_find(m, "width", false);
    WasmMdEntry *h = mv_md_find(m, "height", false);
    if (strcmp(k, "crop") || !w || !h) { RET(0); return; }
    uint32_t right = STK(0), bottom = STK(1);
    if (ARG(2)) ST32(ARG(2), 0);
    if (ARG(3)) ST32(ARG(3), 0);
    if (right) ST32(right, (uint32_t)(w->ival - 1));
    if (bottom) ST32(bottom, (uint32_t)(h->ival - 1));
    RET(1);
}

// ---- Buffer
static void mv_buf_point(uint32_t b, uint32_t data, uint32_t capacity, uint32_t size) {
    memset(G2H(b), 0, WASM_BUF_BYTES);
    ST32(b + WASM_BUF_DATA, data);
    ST32(b + WASM_BUF_CAPACITY, capacity);
    ST32(b + WASM_BUF_SIZE, size);
}
HLE_FUNC("_ZN5movie6BufferC1Ev", wasm_movie_buf_ctor) { memset(ARGP(0), 0, WASM_BUF_BYTES); }
HLE_FUNC("_ZN5movie6BufferD1Ev", wasm_movie_buf_dtor) { (void)c; }
HLE_FUNC("_ZNK5movie6Buffer4SizeEv", wasm_movie_buf_size) { RET(LD32(ARG(0) + WASM_BUF_SIZE)); }
HLE_FUNC("_ZNK5movie6Buffer6OffsetEv", wasm_movie_buf_offset) { RET(LD32(ARG(0) + WASM_BUF_OFFSET)); }
HLE_FUNC("_ZN5movie6Buffer8SetRangeEii", wasm_movie_buf_range_set) {
    ST32(ARG(0) + WASM_BUF_OFFSET, ARG(1));
    ST32(ARG(0) + WASM_BUF_SIZE, ARG(2));
}
HLE_FUNC("_ZN5movie6Buffer18SetDataAndCapacityEPvj", wasm_movie_buf_data_set) {
    ST32(ARG(0) + WASM_BUF_DATA, ARG(1));
    ST32(ARG(0) + WASM_BUF_CAPACITY, ARG(2));
    *(uint8_t *)G2H(ARG(0) + WASM_BUF_OWNS) = 0;
}

static void *mv_self(Cpu *c) { return mv_handle_get(LD32(ARG(0) + 4)); }

static void mv_event_op(Cpu *c, uint32_t event, const char *fn) {
    if (!event) return;
    uint32_t saved[4];
    memcpy(saved, c->r, sizeof saved);
    c->r[0] = event;
    guest_call(c, guest_sym(fn));
    memcpy(c->r, saved, sizeof saved);
}

static void mv_noop_ok(Cpu *c) { RET(0); }
static void mv_err(Cpu *c) { RET(WASM_MOVIE_ERR); }

static uint32_t wasm_movie_make_vt(HostFn *fns, int n, const char *prefix) {
    uint32_t t = hle_alloc(32 * 4);
    char name[96];
    for (int i = 0; i < 32; i++) {
        snprintf(name, sizeof(name), "<movie/wasm %s slot %d>", prefix, i);
        ST32(t + 4 * i, hle_register(name, i < n ? fns[i] : mv_err));
    }
    return t;
}

// ---- Extractor
typedef struct {
    bool open;
    bool selected;
    bool eof;
    int64_t pts_us;
} WasmExtractor;

static pthread_mutex_t g_mv_ex_lock = PTHREAD_MUTEX_INITIALIZER;

static void mv_ex_open(Cpu *c, WasmExtractor *e, const char *path) {
    if (!e || !path || !path[0]) { RET(WASM_MOVIE_ERR); return; }
    const char *rel = strstr(path, ":/") ? strstr(path, ":/") + 2 : path;
    while (*rel == '/') rel++;
    char url[512];
    snprintf(url, sizeof(url), "/data/romfs/%s", rel);
    LOG("[movie/wasm] open %s -> %s\n", path, url);
    e->open = true;
    e->selected = false;
    e->eof = false;
    e->pts_us = 0;
    js_movie_play(url);
    RET(0);
}
static void mv_ex_open_path(Cpu *c) { mv_ex_open(c, mv_self(c), ARG(1) ? gstr(ARG(1)) : NULL); }
static void mv_ex_open_reader(Cpu *c) { mv_ex_open(c, mv_self(c), ARG(2) ? gstr(ARG(2)) : NULL); }

static void mv_ex_get_track_count(Cpu *c) {
    WasmExtractor *e = mv_self(c);
    if (ARG(1)) ST32(ARG(1), (e && e->open) ? 1u : 0u);
    RET(0);
}
static void mv_ex_get_track_config(Cpu *c) {
    WasmExtractor *e = mv_self(c);
    if (!e || !e->open || (int)ARG(1) != 0) { RET(WASM_MOVIE_ERR); return; }
    WasmMediaData *m = mv_md(ARG(2));
    mv_md_clear(m);
    m->is_video = true;
    mv_md_set_str(m, "mime", "video/avc");
    mv_md_set_int(m, "width", WASM_MOVIE_W);
    mv_md_set_int(m, "height", WASM_MOVIE_H);
    mv_md_set_int(m, "frame-rate", 30);
    mv_md_set_int(m, "max-input-size", 64 << 10);
    mv_md_set_int(m, "durationUs", js_movie_duration_us());
    RET(0);
}
static void mv_ex_select_track(Cpu *c) {
    WasmExtractor *e = mv_self(c);
    if (e && (int)ARG(1) == 0) e->selected = true;
    RET(0);
}
static void mv_ex_unselect_track(Cpu *c) {
    WasmExtractor *e = mv_self(c);
    if (e && (int)ARG(1) == 0) e->selected = false;
    RET(0);
}
static void mv_ex_seek(Cpu *c) {
    WasmExtractor *e = mv_self(c);
    if (!e || !e->open) { RET(WASM_MOVIE_ERR); return; }
    e->pts_us = (int64_t)ARG64(2);
    e->eof = false;
    RET(0);
}
static bool mv_ex_check_eof(WasmExtractor *e) {
    if (!e || !e->open || e->eof) return true;
    if (js_movie_state() != 1) {
        e->eof = true;
        return true;
    }
    return false;
}
static void mv_ex_get_sample_track(Cpu *c) {
    WasmExtractor *e = mv_self(c);
    if (mv_ex_check_eof(e) || !e->selected) { RET(WASM_MOVIE_ERR); return; }
    if (ARG(1)) ST32(ARG(1), 0);
    RET(0);
}
static void mv_ex_read(Cpu *c) {
    WasmExtractor *e = mv_self(c);
    if (mv_ex_check_eof(e) || !e->selected) { RET(WASM_MOVIE_ERR); return; }
    // Pace dummy packets to HTML5 <video> currentTime so the game finishes right when the video ends.
    int64_t now_us = js_movie_time_us();
    while (e->pts_us > now_us + 33333) {
        pthread_mutex_unlock(&g_mv_ex_lock);
        usleep(12000);
        pthread_mutex_lock(&g_mv_ex_lock);
        if (mv_ex_check_eof(e)) { RET(WASM_MOVIE_ERR); return; }
        now_us = js_movie_time_us();
    }
    uint32_t b = ARG(1);
    uint32_t cap = LD32(b + WASM_BUF_CAPACITY);
    uint32_t n = cap >= 16 ? 16 : cap;
    if (n && LD32(b + WASM_BUF_DATA)) memset(G2H(LD32(b + WASM_BUF_DATA)), 0, n);
    ST32(b + WASM_BUF_OFFSET, 0);
    ST32(b + WASM_BUF_SIZE, n);
    RET(0);
}
static void mv_ex_advance(Cpu *c) {
    WasmExtractor *e = mv_self(c);
    if (e && !e->eof) e->pts_us += 33333;
    RET(0);
}
static void mv_ex_get_sample_time(Cpu *c) {
    WasmExtractor *e = mv_self(c);
    if (mv_ex_check_eof(e)) { RET(WASM_MOVIE_ERR); return; }
    uint64_t us = (uint64_t)(e->pts_us >= 0 ? e->pts_us : 0);
    if (ARG(1)) { ST32(ARG(1), (uint32_t)us); ST32(ARG(1) + 4, (uint32_t)(us >> 32)); }
    RET(0);
}
static void mv_ex_buffered_range(Cpu *c) {
    uint64_t dur = (uint64_t)js_movie_duration_us();
    if (ARG(1)) { ST32(ARG(1), 0); ST32(ARG(1) + 4, 0); }
    if (ARG(2)) { ST32(ARG(2), (uint32_t)dur); ST32(ARG(2) + 4, (uint32_t)(dur >> 32)); }
    RET(0);
}
static void mv_ex_dtor(Cpu *c) {
    uint32_t self = ARG(0);
    uint32_t h = LD32(self + 4);
    WasmExtractor *e = mv_handle_get(h);
    if (e) {
        if (e->open) {
            LOG("[movie/wasm] extractor closed\n");
            js_movie_stop();
        }
        free(e);
        mv_handle_free(h);
        ST32(self + 4, 0);
    }
    RET(self);
}

#define MV_EX_LOCKED(fn) \
    static void fn##_l(Cpu *c) { pthread_mutex_lock(&g_mv_ex_lock); fn(c); pthread_mutex_unlock(&g_mv_ex_lock); }
MV_EX_LOCKED(mv_ex_dtor)
MV_EX_LOCKED(mv_ex_open_path)
MV_EX_LOCKED(mv_ex_open_reader)
MV_EX_LOCKED(mv_ex_get_track_count)
MV_EX_LOCKED(mv_ex_get_track_config)
MV_EX_LOCKED(mv_ex_select_track)
MV_EX_LOCKED(mv_ex_unselect_track)
MV_EX_LOCKED(mv_ex_seek)
MV_EX_LOCKED(mv_ex_get_sample_track)
MV_EX_LOCKED(mv_ex_read)
MV_EX_LOCKED(mv_ex_advance)
MV_EX_LOCKED(mv_ex_get_sample_time)
MV_EX_LOCKED(mv_ex_buffered_range)

HLE_FUNC("_ZN5movie9ExtractorC1ENS_13ContainerTypeENS_9CacheSizeE", wasm_movie_ex_ctor) {
    static uint32_t vt;
    if (!vt) {
        HostFn f[16] = {
            mv_ex_dtor_l, mv_ex_dtor_l, mv_ex_open_path_l, mv_noop_ok,
            mv_ex_get_track_count_l, mv_ex_get_track_config_l, mv_ex_select_track_l, mv_ex_unselect_track_l,
            mv_ex_seek_l, mv_ex_get_sample_track_l, mv_ex_read_l, mv_ex_advance_l,
            mv_ex_get_sample_time_l, mv_noop_ok, mv_ex_buffered_range_l, mv_ex_open_reader_l,
        };
        vt = wasm_movie_make_vt(f, 16, "Extractor");
    }
    ST32(ARG(0), vt);
    ST32(ARG(0) + 4, mv_handle_new(calloc(1, sizeof(WasmExtractor))));
}

// ---- Decoder (syncs dummy black NV12 frames with HTML5 <video> overlay)
typedef struct { int idx; int64_t time; uint32_t flags; } WasmOutReady;
typedef struct {
    bool configured;
    bool stopped;
    bool format_told;
    uint32_t events[4];
    uint32_t in_mem[WASM_MOVIE_NIN], in_cap;
    bool in_busy[WASM_MOVIE_NIN];
    uint32_t out_mem[WASM_MOVIE_NOUT], out_cap, out_size[WASM_MOVIE_NOUT];
    bool out_busy[WASM_MOVIE_NOUT];
    WasmOutReady ready[WASM_MOVIE_NOUT];
    int nready;
    pthread_mutex_t lock;
} WasmDecoder;

static void mv_dec_signal(Cpu *c, WasmDecoder *d, int i) {
    pthread_mutex_lock(&d->lock);
    if (!d->stopped) mv_event_op(c, d->events[i], "_ZN2nn2os11SignalEventEPNS0_9EventTypeE");
    pthread_mutex_unlock(&d->lock);
}
static void mv_dec_out_fmt(WasmMediaData *m) {
    mv_md_clear(m);
    mv_md_set_str(m, "mime", "video/raw");
    mv_md_set_int(m, "width", WASM_MOVIE_W);
    mv_md_set_int(m, "height", WASM_MOVIE_H);
    mv_md_set_int(m, "stride", WASM_MOVIE_W);
    mv_md_set_int(m, "slice-height", WASM_MOVIE_H);
    mv_md_set_int(m, "color-format", 21);
    mv_md_set_int(m, "nv12-y-stride", WASM_MOVIE_W);
    mv_md_set_int(m, "nv12-y-offset", 0);
    mv_md_set_int(m, "nv12-uv-offset", WASM_MOVIE_W * WASM_MOVIE_H);
    mv_md_set_int(m, "nv12-colorspace", 0);
}
static void mv_dec_configure(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    if (!d) { RET(WASM_MOVIE_ERR); return; }
    d->in_cap = 64 << 10;
    d->out_cap = (uint32_t)(WASM_MOVIE_W * WASM_MOVIE_H * 3 / 2);
    for (int i = 0; i < WASM_MOVIE_NIN; i++) d->in_mem[i] = mv_buf_get(d->in_cap);
    for (int i = 0; i < WASM_MOVIE_NOUT; i++) {
        d->out_mem[i] = mv_buf_get(d->out_cap);
        uint8_t *p = G2H(d->out_mem[i]);
        memset(p, 0, WASM_MOVIE_W * WASM_MOVIE_H);
        memset(p + WASM_MOVIE_W * WASM_MOVIE_H, 128, (size_t)WASM_MOVIE_W * WASM_MOVIE_H / 2);
    }
    d->configured = true;
    LOG("[movie/wasm] decoder configured (%dx%d NV12 proxy)\n", WASM_MOVIE_W, WASM_MOVIE_H);
    RET(0);
}
static void mv_dec_register_events(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    for (int i = 0; i < 4; i++) d->events[i] = LD32(ARG(1) + 4 * i);
    RET(0);
}
static void mv_dec_get_output_format(Cpu *c) { mv_dec_out_fmt(mv_md(ARG(1))); RET(0); }
static void mv_dec_get_output_buf_format(Cpu *c) { mv_dec_out_fmt(mv_md(ARG(2))); RET(0); }
static void mv_dec_start(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    pthread_mutex_lock(&d->lock);
    d->stopped = false;
    pthread_mutex_unlock(&d->lock);
    mv_dec_signal(c, d, 0);
    RET(0);
}
static void mv_dec_stop(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    pthread_mutex_lock(&d->lock);
    if (!d->stopped) {
        d->stopped = true;
        LOG("[movie/wasm] decoder stopped\n");
        js_movie_stop();
        for (int i = 0; i < 4; i++) mv_event_op(c, d->events[i], "_ZN2nn2os10ClearEventEPNS0_9EventTypeE");
    }
    pthread_mutex_unlock(&d->lock);
    RET(0);
}
static void mv_dec_flush(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    pthread_mutex_lock(&d->lock);
    d->nready = 0;
    memset(d->in_busy, 0, sizeof d->in_busy);
    memset(d->out_busy, 0, sizeof d->out_busy);
    pthread_mutex_unlock(&d->lock);
    RET(0);
}
static void mv_dec_acquire_input(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    pthread_mutex_lock(&d->lock);
    int idx = -1, free_n = 0;
    for (int i = 0; i < WASM_MOVIE_NIN; i++) {
        if (!d->in_busy[i]) { if (idx < 0) idx = i; else free_n++; }
    }
    if (idx >= 0) d->in_busy[idx] = true;
    pthread_mutex_unlock(&d->lock);
    if (idx < 0) { RET(WASM_MOVIE_ERR); return; }
    ST32(ARG(1), (uint32_t)idx);
    if (ARG(2)) ST32(ARG(2), (uint32_t)free_n);
    RET(0);
}
static void mv_dec_get_input_buffer(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    int i = (int)ARG(1);
    if (i < 0 || i >= WASM_MOVIE_NIN) { RET(WASM_MOVIE_ERR); return; }
    mv_buf_point(ARG(2), d->in_mem[i], d->in_cap, 0);
    RET(0);
}
static void mv_dec_send_input(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    int idx = (int)ARG(1);
    int64_t time = (int64_t)(((uint64_t)STK(1) << 32) | STK(0));
    uint32_t flags = STK(2);
    bool produced = false;
    pthread_mutex_lock(&d->lock);
    if (idx >= 0 && idx < WASM_MOVIE_NIN) d->in_busy[idx] = false;
    int slot = -1;
    for (int i = 0; i < WASM_MOVIE_NOUT; i++) {
        if (!d->out_busy[i]) { slot = i; break; }
    }
    if (slot >= 0 && d->nready < WASM_MOVIE_NOUT) {
        uint32_t out_flags = (flags & WASM_MOVIE_EOS) ? WASM_MOVIE_EOS : 0u;
        d->out_busy[slot] = true;
        d->out_size[slot] = out_flags ? 0u : d->out_cap;
        d->ready[d->nready++] = (WasmOutReady){slot, time, out_flags};
        produced = true;
    }
    pthread_mutex_unlock(&d->lock);
    mv_dec_signal(c, d, 0);
    if (produced && !d->format_told) {
        d->format_told = true;
        mv_dec_signal(c, d, 2);
    }
    if (produced) mv_dec_signal(c, d, 1);
    RET(0);
}
static void mv_dec_acquire_output(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    pthread_mutex_lock(&d->lock);
    if (!d->nready) { pthread_mutex_unlock(&d->lock); RET(WASM_MOVIE_ERR); return; }
    WasmOutReady r = d->ready[0];
    memmove(d->ready, d->ready + 1, (size_t)(--d->nready) * sizeof *d->ready);
    int remaining = d->nready;
    pthread_mutex_unlock(&d->lock);
    ST32(ARG(1), (uint32_t)r.idx);
    if (ARG(2)) { ST32(ARG(2), (uint32_t)r.time); ST32(ARG(2) + 4, (uint32_t)((uint64_t)r.time >> 32)); }
    if (ARG(3)) ST32(ARG(3), r.flags);
    if (STK(0)) ST32(STK(0), (uint32_t)remaining);
    RET(0);
}
static void mv_dec_get_output_buffer(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    int i = (int)ARG(1);
    uint32_t b = ARG(2);
    if (i < 0 || i >= WASM_MOVIE_NOUT) { RET(WASM_MOVIE_ERR); return; }
    uint32_t data = LD32(b + WASM_BUF_DATA), cap = LD32(b + WASM_BUF_CAPACITY), off = LD32(b + WASM_BUF_OFFSET);
    if (data && cap) {
        uint32_t n = d->out_size[i];
        if (off > cap) off = cap;
        if (n > cap - off) n = cap - off;
        memcpy(G2H(data + off), G2H(d->out_mem[i]), n);
        ST32(b + WASM_BUF_SIZE, n);
    } else {
        mv_buf_point(b, d->out_mem[i], d->out_cap, d->out_size[i]);
    }
    RET(0);
}
static void mv_dec_get_output_buffer_md(Cpu *c) {
    uint32_t md_arg = ARG(3);
    mv_dec_get_output_buffer(c);
    if (md_arg) mv_dec_out_fmt(mv_md(md_arg));
}
static void mv_dec_get_output_buffer_size(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    if (ARG(1)) ST32(ARG(1), d->out_cap);
    if (ARG(2)) ST32(ARG(2), WASM_MOVIE_NOUT);
    RET(0);
}
static void mv_dec_release_output(Cpu *c) {
    WasmDecoder *d = mv_self(c);
    mv_dec_signal(c, d, 0);
    int i = (int)ARG(1);
    pthread_mutex_lock(&d->lock);
    if (i >= 0 && i < WASM_MOVIE_NOUT) d->out_busy[i] = false;
    pthread_mutex_unlock(&d->lock);
    RET(0);
}
static void mv_dec_dtor(Cpu *c) {
    uint32_t self = ARG(0);
    uint32_t h = LD32(self + 4);
    WasmDecoder *d = mv_handle_get(h);
    if (!d) return;
    mv_dec_stop(c);
    pthread_mutex_lock(&d->lock);
    for (int i = 0; i < WASM_MOVIE_NIN; i++) mv_buf_put(d->in_mem[i], d->in_cap);
    for (int i = 0; i < WASM_MOVIE_NOUT; i++) mv_buf_put(d->out_mem[i], d->out_cap);
    pthread_mutex_unlock(&d->lock);
    pthread_mutex_destroy(&d->lock);
    free(d);
    mv_handle_free(h);
    ST32(self + 4, 0);
    RET(self);
}

HLE_FUNC("_ZN5movie7DecoderC1ENS_11DecoderTypeENS_19DecoderOutputFormatENS_11DecoderModeE", wasm_movie_dec_ctor) {
    static uint32_t vt;
    if (!vt) {
        HostFn f[19] = {
            mv_dec_dtor, mv_dec_dtor, mv_dec_configure, mv_dec_register_events,
            mv_dec_get_output_format, mv_dec_start, mv_dec_stop, mv_dec_flush,
            mv_dec_flush, mv_dec_acquire_input, mv_dec_get_input_buffer, mv_dec_send_input,
            mv_dec_acquire_output, mv_dec_get_output_buffer, mv_dec_get_output_buffer_size, mv_dec_release_output,
            mv_noop_ok, mv_dec_get_output_buffer_md, mv_dec_get_output_buf_format,
        };
        vt = wasm_movie_make_vt(f, 19, "Decoder");
    }
    WasmDecoder *d = calloc(1, sizeof *d);
    pthread_mutex_init(&d->lock, NULL);
    ST32(ARG(0), vt);
    ST32(ARG(0) + 4, mv_handle_new(d));
}

void movie_init(void) {}

// ---- Vulkan debug/MSAA globals referenced by runtime/host_input.c
volatile int g_shadow_scissor_mode = 0;
volatile int g_clear_draw = 0;
volatile int g_gpuprof_request = 0;
void vk_cycle_msaa(void) {}
void vk_set_msaa(int samples) { (void)samples; }

// ---- Second display stubs (desktop/Android dual-screen)
void second_display_tick(void) {}
bool second_display_event(const SDL_Event *e) { (void)e; return false; }
bool second_display_window_open(void) { return false; }

// ---- Desktop-only SDL3 process/dialog APIs not implemented in Emscripten's SDL3 port
SDL_Process *SDL_CreateProcessWithProperties(SDL_PropertiesID props) { (void)props; return NULL; }
SDL_PropertiesID SDL_GetProcessProperties(SDL_Process *process) { (void)process; return 0; }
void SDL_DestroyProcess(SDL_Process *process) { (void)process; }
void SDL_ShowOpenFolderDialog(SDL_DialogFileCallback callback, void *userdata, SDL_Window *window, const char *default_location, bool allow_many) {
    (void)default_location; (void)allow_many; (void)window;
    if (callback) callback(userdata, NULL, -1);
}

// ---- runtime/overlay.cpp & runtime/settings_panel.cpp (when built without ImGui backend)
#ifdef MHGU_WASM_NO_IMGUI
void overlay_init(const char *font_path, const char *cjk_font, float font_size) {
    (void)font_path; (void)cjk_font; (void)font_size;
}
void overlay_init_early(void) {}
bool overlay_enabled(void) { return false; }
bool overlay_menu_open(void) { return false; }
bool overlay_wants_text(void) { return false; }
bool overlay_settings_dirty(void) { return false; }
void overlay_request_close(void) {}
void overlay_face_positions(const int positions[4]) { (void)positions; }
int overlay_face_position(int semantic) { return semantic; }
void overlay_toggle_settings(void) {}
void overlay_menu_chord(void) {}
void overlay_notice(const char *title, const char *text) { (void)title; (void)text; }
void overlay_notice_for(const char *title, const char *text, uint32_t ms) { (void)title; (void)text; (void)ms; }
void overlay_notice_replace(const char *title, const char *text, uint32_t ms) { (void)title; (void)text; (void)ms; }
bool overlay_notice_drawn(void) { return false; }
void overlay_notice_hold(bool hold) { (void)hold; }
bool overlay_event(const SDL_Event *e) { (void)e; return false; }
void overlay_pad(const OverlayPad *p) { (void)p; }
void overlay_frame(void *cpu) { (void)cpu; }
bool overlay_busy(void) { return false; }
uint64_t overlay_user_texture_add(uint32_t tex, const void *view) { (void)tex; (void)view; return 0; }
bool overlay_user_texture_remove(uint64_t id) { (void)id; return false; }

bool settings_panel_pad_capture(void) { return false; }
bool settings_panel_controller_capture(void) { return false; }
void settings_panel_controller(int btn, bool down) { (void)btn; (void)down; }
void settings_panel_pad(int btn, bool down) { (void)btn; (void)down; }
#endif

#endif // __EMSCRIPTEN__
