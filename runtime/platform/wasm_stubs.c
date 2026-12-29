// Minimal WebAssembly stubs for desktop-only subsystems excluded by wasm/wasm.mk
// (FFmpeg movies, ENet/ryusrv/LDN/Discord networking, native DLL engine modules,
// Vulkan/ImGui overlay when building without ImGui, and desktop-only SDL3 APIs).
#ifdef __EMSCRIPTEN__

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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

// ---- runtime/hle/movie.c (skip movies gracefully until WebCodecs/FFmpeg Wasm backend is added)
#define WASM_MOVIE_ERR 0x1000u

static void wasm_movie_noop_ok(Cpu *c) { RET(0); }
static void wasm_movie_err(Cpu *c) { RET(WASM_MOVIE_ERR); }
static void wasm_movie_dtor(Cpu *c) { RET(ARG(0)); }
static void wasm_movie_get_track_count(Cpu *c) {
    if (ARG(1)) ST32(ARG(1), 0);
    RET(0);
}
static void wasm_movie_open(Cpu *c) {
    static int logged;
    if (logged++ < 5) LOG("[movie/wasm] skipping cutscene (WebCodecs/FFmpeg backend not linked yet)\n");
    RET(WASM_MOVIE_ERR);
}
static void wasm_movie_buf_range(Cpu *c) {
    if (ARG(1)) { ST32(ARG(1), 0); ST32(ARG(1) + 4, 0); }
    if (ARG(2)) { ST32(ARG(2), 0); ST32(ARG(2) + 4, 0); }
    RET(0);
}
static void wasm_movie_get_out_size(Cpu *c) {
    if (ARG(1)) ST32(ARG(1), 0);
    if (ARG(2)) ST32(ARG(2), 0);
    RET(0);
}

static uint32_t wasm_movie_make_vt(HostFn *fns, int n, const char *prefix) {
    uint32_t t = hle_alloc(32 * 4);
    char name[96];
    for (int i = 0; i < 32; i++) {
        snprintf(name, sizeof(name), "<movie/wasm %s slot %d>", prefix, i);
        ST32(t + 4 * i, hle_register(name, i < n ? fns[i] : wasm_movie_err));
    }
    return t;
}

HLE_FUNC("_ZN5movie12SetAllocatorEPFPvjjS0_EPFvS0_S0_EPFS0_S0_jS0_ES0_", wasm_movie_set_allocator) { RET(0); }
HLE_FUNC("_ZN5movie11SetCoreMaskEy", wasm_movie_set_core_mask) { RET(0); }
HLE_FUNC("_ZN5movie9MediaDataC1Ev", wasm_movie_md_ctor) { ST32(ARG(0), 0); }
HLE_FUNC("_ZN5movie9MediaDataD1Ev", wasm_movie_md_dtor) { ST32(ARG(0), 0); }
HLE_FUNC("_ZN5movie9MediaData5ClearEv", wasm_movie_md_clear) { (void)c; }
HLE_FUNC("_ZNK5movie9MediaData9FindInt32EPKcPi", wasm_movie_md_fi32) { RET(0); }
HLE_FUNC("_ZNK5movie9MediaData9FindInt64EPKcPx", wasm_movie_md_fi64) { RET(0); }
HLE_FUNC("_ZNK5movie9MediaData10FindStringEPKcPS2_", wasm_movie_md_fstr) { RET(0); }
HLE_FUNC("_ZNK5movie9MediaData8FindRectEPKcPiS3_S3_S3_", wasm_movie_md_frect) { RET(0); }
HLE_FUNC("_ZN5movie6BufferC1Ev", wasm_movie_buf_ctor) { memset(ARGP(0), 0, 0x24); }
HLE_FUNC("_ZN5movie6BufferD1Ev", wasm_movie_buf_dtor) { (void)c; }
HLE_FUNC("_ZNK5movie6Buffer4SizeEv", wasm_movie_buf_size) { RET(LD32(ARG(0) + 4)); }
HLE_FUNC("_ZNK5movie6Buffer6OffsetEv", wasm_movie_buf_offset) { RET(LD32(ARG(0))); }
HLE_FUNC("_ZN5movie6Buffer8SetRangeEii", wasm_movie_buf_range_set) { ST32(ARG(0), ARG(1)); ST32(ARG(0) + 4, ARG(2)); }
HLE_FUNC("_ZN5movie6Buffer18SetDataAndCapacityEPvj", wasm_movie_buf_data_set) {
    ST32(ARG(0) + 0x20, ARG(1));
    ST32(ARG(0) + 0x14, ARG(2));
    *(uint8_t *)G2H(ARG(0) + 0x10) = 0;
}

HLE_FUNC("_ZN5movie9ExtractorC1ENS_13ContainerTypeENS_9CacheSizeE", wasm_movie_ex_ctor) {
    static uint32_t vt;
    if (!vt) {
        HostFn f[16] = {
            wasm_movie_dtor, wasm_movie_dtor, wasm_movie_open, wasm_movie_noop_ok,
            wasm_movie_get_track_count, wasm_movie_err, wasm_movie_noop_ok, wasm_movie_noop_ok,
            wasm_movie_err, wasm_movie_err, wasm_movie_err, wasm_movie_noop_ok,
            wasm_movie_err, wasm_movie_noop_ok, wasm_movie_buf_range, wasm_movie_open,
        };
        vt = wasm_movie_make_vt(f, 16, "Extractor");
    }
    ST32(ARG(0), vt);
    ST32(ARG(0) + 4, 0);
}

HLE_FUNC("_ZN5movie7DecoderC1ENS_11DecoderTypeENS_19DecoderOutputFormatENS_11DecoderModeE", wasm_movie_dec_ctor) {
    static uint32_t vt;
    if (!vt) {
        HostFn f[19] = {
            wasm_movie_dtor, wasm_movie_dtor, wasm_movie_err, wasm_movie_noop_ok,
            wasm_movie_err, wasm_movie_err, wasm_movie_noop_ok, wasm_movie_noop_ok,
            wasm_movie_noop_ok, wasm_movie_err, wasm_movie_err, wasm_movie_err,
            wasm_movie_err, wasm_movie_err, wasm_movie_get_out_size, wasm_movie_noop_ok,
            wasm_movie_noop_ok, wasm_movie_err, wasm_movie_err,
        };
        vt = wasm_movie_make_vt(f, 19, "Decoder");
    }
    ST32(ARG(0), vt);
    ST32(ARG(0) + 4, 0);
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
