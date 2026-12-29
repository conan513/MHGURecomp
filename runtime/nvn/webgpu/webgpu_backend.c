// WebGPU backend for MHGURecomp's NVN layer (Emscripten <webgpu/webgpu.h>).
//
// Files in runtime/nvn/webgpu/:
//   wgpu_internal.h  - shared structs, draw state, declarations
//   wgpu_textures.c  - NVN -> WGPUTextureFormat table, texture upload/lifecycle, samplers
//   wgpu_buffers.c   - per-frame VB/IB/UBO/SSBO GPU upload rings
//   wgpu_pipeline.c  - render pipeline cache & NVN state mapping
//   wgpu_shaders.c   - WGSL compilation, program registry, bind group layouts, blit pass
//   wgpu_wgsl.c      - direct Maxwell GLSL -> WGSL transpiler
//   webgpu_backend.c - instance/adapter/device/surface, frame recorder, WebGPU replay & present

#if !defined(MHGU_NULL_BACKEND) && defined(__EMSCRIPTEN__)

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <emscripten.h>
#include <emscripten/html5.h>
#include <webgpu/webgpu.h>

#include "wgpu_internal.h"
#include "../../config.h"
#include "../../log.h"
#include "../../platform.h"

WgpuState g_wgpu = {
    .width = 1280,
    .height = 720,
    .last_clear = {0.04, 0.06, 0.11, 1.0},
    .ds = {.render_enable = true, .depth_range = {0.0f, 1.0f}, .channel_mask = 0xFFFFFFFFu},
};

static volatile int g_adapter_done;
static volatile int g_device_done;

// Fallback WebGPU resources (1x1 white textures per dimension, default samplers, zero UBO, rscale/ltint/alpha_ref)
static WGPUTexture g_dummy_tex;
static WGPUTextureView g_dummy_view;
static WGPUTexture g_dummy_tex_1d;
static WGPUTextureView g_dummy_view_1d;
static WGPUTexture g_dummy_tex_3d;
static WGPUTextureView g_dummy_view_3d;
static WGPUTexture g_dummy_tex_cube;
static WGPUTextureView g_dummy_view_cube;
static WGPUTextureView g_dummy_view_cube_arr;
static WGPUTextureView g_dummy_view_2d_arr;
static WGPUTexture g_dummy_tex_depth;
static WGPUTextureView g_dummy_view_depth;
static WGPUSampler g_dummy_samp;
static WGPUSampler g_dummy_cmp_samp;
static WGPUBuffer g_zero_ubo;
static WGPUBuffer g_zero_ssbo;
static WGPUBuffer g_rscale_ubo;
static WGPUBuffer g_tint_ubo;
static WGPUBuffer g_alpha_ref_ubo;

static void on_device_error(WGPUDevice const *device, WGPUErrorType type, WGPUStringView message, void *userdata1, void *userdata2);
static void configure_surface(uint32_t width, uint32_t height);

static WGPUTexture make_white_tex(WGPUTextureDimension dim, uint32_t depth_or_layers) {
    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.size = (WGPUExtent3D){1, 1, depth_or_layers};
    td.mipLevelCount = 1;
    td.sampleCount = 1;
    td.dimension = dim;
    td.format = WGPUTextureFormat_RGBA8Unorm;
    td.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
    WGPUTexture tex = wgpuDeviceCreateTexture(g_wgpu.device, &td);
    if (!tex) return NULL;
    const uint8_t white[4] = {255, 255, 255, 255};
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.bytesPerRow = 4;
    layout.rowsPerImage = 1;
    WGPUExtent3D ext = {1, 1, 1};
    for (uint32_t z = 0; z < depth_or_layers; z++) {
        WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
        dst.texture = tex;
        dst.origin = (WGPUOrigin3D){0, 0, z};
        wgpuQueueWriteTexture(g_wgpu.queue, &dst, white, 4, &layout, &ext);
    }
    return tex;
}

static WGPUTextureView dummy_view_for(uint8_t textype, bool shadow) {
    if (shadow) return g_dummy_view_depth ? g_dummy_view_depth : g_dummy_view;
    switch (textype) {
        case TEXTYPE_1D:         return g_dummy_view_1d ? g_dummy_view_1d : g_dummy_view;
        case TEXTYPE_3D:         return g_dummy_view_3d ? g_dummy_view_3d : g_dummy_view;
        case TEXTYPE_CUBE:       return g_dummy_view_cube ? g_dummy_view_cube : g_dummy_view;
        case TEXTYPE_2D_ARRAY:   return g_dummy_view_2d_arr ? g_dummy_view_2d_arr : g_dummy_view;
        case TEXTYPE_CUBE_ARRAY: return g_dummy_view_cube_arr ? g_dummy_view_cube_arr : g_dummy_view;
        default:                 return g_dummy_view;
    }
}

static void create_fallback_resources(void) {
    if (!g_wgpu.device || !g_wgpu.queue) return;

    g_dummy_tex = make_white_tex(WGPUTextureDimension_2D, 1);
    if (g_dummy_tex) g_dummy_view = wgpuTextureCreateView(g_dummy_tex, NULL);

    g_dummy_tex_1d = make_white_tex(WGPUTextureDimension_1D, 1);
    if (g_dummy_tex_1d) {
        WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        vd.dimension = WGPUTextureViewDimension_1D;
        vd.format = WGPUTextureFormat_RGBA8Unorm;
        vd.mipLevelCount = 1;
        vd.arrayLayerCount = 1;
        g_dummy_view_1d = wgpuTextureCreateView(g_dummy_tex_1d, &vd);
    }

    g_dummy_tex_3d = make_white_tex(WGPUTextureDimension_3D, 1);
    if (g_dummy_tex_3d) {
        WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        vd.dimension = WGPUTextureViewDimension_3D;
        vd.format = WGPUTextureFormat_RGBA8Unorm;
        vd.mipLevelCount = 1;
        vd.arrayLayerCount = 1;
        g_dummy_view_3d = wgpuTextureCreateView(g_dummy_tex_3d, &vd);
    }

    g_dummy_tex_cube = make_white_tex(WGPUTextureDimension_2D, 6);
    if (g_dummy_tex_cube) {
        WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        vd.format = WGPUTextureFormat_RGBA8Unorm;
        vd.mipLevelCount = 1;
        vd.dimension = WGPUTextureViewDimension_Cube;
        vd.arrayLayerCount = 6;
        g_dummy_view_cube = wgpuTextureCreateView(g_dummy_tex_cube, &vd);
        vd.dimension = WGPUTextureViewDimension_CubeArray;
        g_dummy_view_cube_arr = wgpuTextureCreateView(g_dummy_tex_cube, &vd);
        vd.dimension = WGPUTextureViewDimension_2DArray;
        vd.arrayLayerCount = 1;
        g_dummy_view_2d_arr = wgpuTextureCreateView(g_dummy_tex_cube, &vd);
    }

    WGPUTextureDescriptor dtd = WGPU_TEXTURE_DESCRIPTOR_INIT;
    dtd.size = (WGPUExtent3D){1, 1, 1};
    dtd.mipLevelCount = 1;
    dtd.sampleCount = 1;
    dtd.dimension = WGPUTextureDimension_2D;
    dtd.format = WGPUTextureFormat_Depth32Float;
    dtd.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment;
    g_dummy_tex_depth = wgpuDeviceCreateTexture(g_wgpu.device, &dtd);
    if (g_dummy_tex_depth) g_dummy_view_depth = wgpuTextureCreateView(g_dummy_tex_depth, NULL);

    WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
    sd.minFilter = WGPUFilterMode_Linear;
    sd.magFilter = WGPUFilterMode_Linear;
    sd.addressModeU = WGPUAddressMode_ClampToEdge;
    sd.addressModeV = WGPUAddressMode_ClampToEdge;
    sd.addressModeW = WGPUAddressMode_ClampToEdge;
    g_dummy_samp = wgpuDeviceCreateSampler(g_wgpu.device, &sd);

    sd.compare = WGPUCompareFunction_LessEqual;
    g_dummy_cmp_samp = wgpuDeviceCreateSampler(g_wgpu.device, &sd);

    // 64 KB zeroed fallback uniform & storage buffers
    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    bd.size = 65536;
    g_zero_ubo = wgpuDeviceCreateBuffer(g_wgpu.device, &bd);

    bd.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
    bd.size = 65536;
    g_zero_ssbo = wgpuDeviceCreateBuffer(g_wgpu.device, &bd);

    // Default rscale buffer (read-only storage to stay under 12 UBO/stage limit): 67 x vec4<f32>
    float rscale[67 * 4];
    memset(rscale, 0, sizeof(rscale));
    rscale[0] = 1.0f; rscale[1] = 1.0f; rscale[2] = 0.0f; rscale[3] = 0.0f;
    for (int i = 1; i <= 64; i++) {
        rscale[i * 4 + 0] = 1.0f; rscale[i * 4 + 1] = 1.0f;
        rscale[i * 4 + 2] = 1.0f; rscale[i * 4 + 3] = 1.0f;
    }
    rscale[66 * 4 + 0] = -1.0f;
    bd.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
    bd.size = sizeof(rscale);
    g_rscale_ubo = wgpuDeviceCreateBuffer(g_wgpu.device, &bd);
    if (g_rscale_ubo) wgpuQueueWriteBuffer(g_wgpu.queue, g_rscale_ubo, 0, rscale, sizeof(rscale));

    // Zeroed tint (2 x vec4) & alpha_ref (1 x vec4)
    bd.size = 32;
    g_tint_ubo = wgpuDeviceCreateBuffer(g_wgpu.device, &bd);
    bd.size = 16;
    g_alpha_ref_ubo = wgpuDeviceCreateBuffer(g_wgpu.device, &bd);
}

static void finish_wgpu_setup(void) {
    g_wgpu.queue = wgpuDeviceGetQueue(g_wgpu.device);
    g_wgpu.surface_format = WGPUTextureFormat_BGRA8Unorm;

    WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
    if (wgpuSurfaceGetCapabilities(g_wgpu.surface, g_wgpu.adapter, &caps) == WGPUStatus_Success && caps.formatCount > 0) {
        g_wgpu.surface_format = caps.formats[0];
        wgpuSurfaceCapabilitiesFreeMembers(caps);
    }

    configure_surface(g_wgpu.width, g_wgpu.height);
    create_fallback_resources();
    wgpu_buffers_init();
    wgpu_pipeline_init();
    wgpu_shaders_init();
    g_wgpu.ready = true;
    LOG("[webgpu] ready (%ux%u, format=%d, BC=%d, ASTC=%d, f32filter=%d)\n",
        g_wgpu.width, g_wgpu.height, (int)g_wgpu.surface_format,
        (int)g_wgpu.feat_bc, (int)g_wgpu.feat_astc, (int)g_wgpu.feat_float32_filterable);
}

static void on_device_ready(WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void *userdata1, void *userdata2) {
    (void)userdata1;
    (void)userdata2;
    if (status == WGPURequestDeviceStatus_Success && device) {
        g_wgpu.device = device;
        LOG("[webgpu] device acquired\n");
        finish_wgpu_setup();
    } else {
        LOG("[webgpu] device request failed (%d): %.*s\n", (int)status, (int)message.length, message.data ? message.data : "");
        g_wgpu.failed = true;
    }
    g_device_done = 1;
}

static void on_adapter_ready(WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void *userdata1, void *userdata2) {
    (void)userdata1;
    (void)userdata2;
    if (status == WGPURequestAdapterStatus_Success && adapter) {
        g_wgpu.adapter = adapter;
        LOG("[webgpu] adapter acquired\n");

        g_wgpu.feat_bc = wgpuAdapterHasFeature(g_wgpu.adapter, WGPUFeatureName_TextureCompressionBC);
        g_wgpu.feat_astc = wgpuAdapterHasFeature(g_wgpu.adapter, WGPUFeatureName_TextureCompressionASTC);
        g_wgpu.feat_float32_filterable = wgpuAdapterHasFeature(g_wgpu.adapter, WGPUFeatureName_Float32Filterable);

        WGPUFeatureName req_feats[3];
        size_t req_count = 0;
        if (g_wgpu.feat_bc) req_feats[req_count++] = WGPUFeatureName_TextureCompressionBC;
        if (g_wgpu.feat_float32_filterable) req_feats[req_count++] = WGPUFeatureName_Float32Filterable;

        WGPUDeviceDescriptor ddesc = WGPU_DEVICE_DESCRIPTOR_INIT;
        ddesc.label = (WGPUStringView){.data = "MHGURecomp", .length = 10};
        ddesc.requiredFeatureCount = req_count;
        ddesc.requiredFeatures = req_count ? req_feats : NULL;
        ddesc.uncapturedErrorCallbackInfo.callback = on_device_error;

        WGPURequestDeviceCallbackInfo dcb = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
        dcb.mode = WGPUCallbackMode_AllowSpontaneous;
        dcb.callback = on_device_ready;

        LOG("[webgpu] requesting device (async)...\n");
        wgpuAdapterRequestDevice(g_wgpu.adapter, &ddesc, dcb);
    } else {
        LOG("[webgpu] adapter request failed (%d): %.*s\n", (int)status, (int)message.length, message.data ? message.data : "");
        g_wgpu.failed = true;
    }
    g_adapter_done = 1;
}

static void on_device_error(WGPUDevice const *device, WGPUErrorType type, WGPUStringView message, void *userdata1, void *userdata2) {
    (void)device;
    (void)userdata1;
    (void)userdata2;
    static uint32_t err_count;
    err_count++;
    if (err_count <= 20 || (err_count % 500) == 0) {
        LOG("[webgpu] error #%u (%d): %.*s\n", err_count, (int)type, (int)message.length, message.data ? message.data : "");
    }
}

static void configure_surface(uint32_t width, uint32_t height) {
    if (!g_wgpu.surface || !g_wgpu.device) return;
    if (width == 0 || height == 0) return;

    g_wgpu.width = width;
    g_wgpu.height = height;

    WGPUSurfaceConfiguration cfg = WGPU_SURFACE_CONFIGURATION_INIT;
    cfg.device = g_wgpu.device;
    cfg.format = g_wgpu.surface_format;
    cfg.usage = WGPUTextureUsage_RenderAttachment;
    cfg.width = width;
    cfg.height = height;
    cfg.presentMode = WGPUPresentMode_Fifo;
    cfg.alphaMode = WGPUCompositeAlphaMode_Auto;
    wgpuSurfaceConfigure(g_wgpu.surface, &cfg);
}

static atomic_bool g_init_started;

void backend_init(void) {
    if (g_wgpu.ready || g_wgpu.failed) return;
    if (atomic_exchange(&g_init_started, true)) return;
    LOG("[webgpu] initializing WebGPU NVN backend...\n");

    int has_gpu = EM_ASM_INT({
        return (typeof navigator !== 'undefined' && !!navigator.gpu) ? 1 : 0;
    });
    if (!has_gpu) {
        LOG("[webgpu] navigator.gpu not available in this browser/worker. Running headless.\n");
        g_wgpu.failed = true;
        return;
    }

    WGPUInstanceDescriptor idesc = WGPU_INSTANCE_DESCRIPTOR_INIT;
    g_wgpu.instance = wgpuCreateInstance(&idesc);
    if (!g_wgpu.instance) {
        LOG("[webgpu] wgpuCreateInstance failed\n");
        g_wgpu.failed = true;
        return;
    }

    WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvas_desc = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
    canvas_desc.selector = (WGPUStringView){.data = "#canvas", .length = 7};
    WGPUSurfaceDescriptor sdesc = WGPU_SURFACE_DESCRIPTOR_INIT;
    sdesc.nextInChain = &canvas_desc.chain;
    g_wgpu.surface = wgpuInstanceCreateSurface(g_wgpu.instance, &sdesc);
    if (!g_wgpu.surface) {
        LOG("[webgpu] wgpuInstanceCreateSurface(#canvas) failed\n");
        g_wgpu.failed = true;
        return;
    }

    WGPURequestAdapterOptions aopts = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
    aopts.compatibleSurface = g_wgpu.surface;
    aopts.powerPreference = WGPUPowerPreference_HighPerformance;

    WGPURequestAdapterCallbackInfo acb = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
    acb.mode = WGPUCallbackMode_AllowSpontaneous;
    acb.callback = on_adapter_ready;

    LOG("[webgpu] requesting adapter (async)...\n");
    g_adapter_done = 0;
    g_device_done = 0;
    wgpuInstanceRequestAdapter(g_wgpu.instance, &aopts, acb);
}

void backend_loading_screen(void) {
    if (!g_wgpu.ready) return;
    backend_present(NULL);
}

bool shader_prewarm_progress(uint64_t *done, uint64_t *total) {
    if (done) *done = 0;
    if (total) *total = 0;
    return false;
}

// ============================================================================
// Cross-thread program translation queue
// ============================================================================
#define PROG_QUEUE_MAX 512
static const NvnProgram *g_prog_queue[PROG_QUEUE_MAX];
static atomic_uint g_prog_q_head;
static atomic_uint g_prog_q_tail;

static void wgpu_queue_program_translate(const NvnProgram *p) {
    if (!p) return;
    WgpuProgram *wp = (WgpuProgram *)p->backend;
    if (wp && wp->translated) return;
    uint32_t tail = atomic_load(&g_prog_q_tail);
    uint32_t next = (tail + 1u) % PROG_QUEUE_MAX;
    if (next == atomic_load(&g_prog_q_head)) return;
    g_prog_queue[tail] = p;
    atomic_store(&g_prog_q_tail, next);
}

static void wgpu_drain_program_queue(void) {
    int budget = 16; // keep UI responsive while lazily compiling shaders
    while (budget-- > 0) {
        uint32_t head = atomic_load(&g_prog_q_head);
        uint32_t tail = atomic_load(&g_prog_q_tail);
        if (head == tail) break;
        const NvnProgram *p = g_prog_queue[head];
        atomic_store(&g_prog_q_head, (head + 1u) % PROG_QUEUE_MAX);
        wgpu_program_ensure_translated(p);
    }
}

// ============================================================================
// Double-buffered CPU frame snapshot recorder (guest thread -> WebGPU thread)
// ============================================================================
enum { FOP_CLEAR = 1, FOP_CLEAR_DEPTH = 2, FOP_DRAW = 3 };

typedef struct WgpuSliceRef {
    uint32_t off;  // offset inside frame arena
    uint32_t size; // byte size (0 = empty)
} WgpuSliceRef;

typedef struct WgpuDedupEntry {
    uint64_t addr;
    uint32_t size;
    WgpuSliceRef ref;
} WgpuDedupEntry;

#define FRAME_DEDUP_MAX 256

typedef struct WgpuFrameOp {
    uint8_t kind;
    bool indexed;
    uint8_t idx_type; // 0=u8, 1=u16, 2=u32
    uint8_t ncolor;
    uint32_t mode;
    uint32_t first;
    uint32_t count;
    int32_t base_vertex;
    uint32_t base_instance;
    uint32_t instances;
    const NvnProgram *program;
    NvnTexture *rt0;
    NvnTexture *depth;
    float clear_rgba[4];
    float clear_depth;
    float viewport[4];
    int32_t scissor[4];
    float depth_range[2];
    uint32_t attrib[16];
    int nattrib;
    uint32_t stream[16][2];
    int nstream;
    uint8_t color_state[4];
    uint8_t blend[8][8];
    float blend_color[4];
    uint32_t channel_mask;
    uint8_t ds[8];
    uint8_t poly[4];
    float poly_offset[3];
    float alpha_ref;
    WgpuSliceRef ib;
    WgpuSliceRef vb[16];
    WgpuSliceRef ubuf[2][18];
    NvnTexture *tex[2][32];
    NvnSamplerDesc *samp[2][32];
} WgpuFrameOp;

typedef struct WgpuFrame {
    uint8_t *arena;
    size_t arena_used;
    size_t arena_cap;
    WgpuFrameOp *ops;
    uint32_t num_ops;
    uint32_t cap_ops;
    WgpuDedupEntry dedup[FRAME_DEDUP_MAX];
    uint32_t num_dedup;
    bool arena_overflow;
    bool has_data;
} WgpuFrame;

static WgpuFrame g_rec_frame;
static WgpuFrame g_ready_frame;
static WgpuFrame g_exec_frame;
static pthread_mutex_t g_frame_lock = PTHREAD_MUTEX_INITIALIZER;

static void frame_reset(WgpuFrame *f) {
    f->arena_used = 0;
    f->num_ops = 0;
    f->num_dedup = 0;
    f->arena_overflow = false;
    f->has_data = false;
}

static WgpuSliceRef frame_alloc_copy(WgpuFrame *f, const void *src, size_t size) {
    WgpuSliceRef ref = {0, 0};
    if (!src || !size) return ref;
    size_t align_off = (f->arena_used + 15u) & ~15u;
    if (align_off + size > f->arena_cap) {
        size_t ncap = f->arena_cap ? f->arena_cap * 2 : (8u << 20);
        while (ncap < align_off + size) ncap *= 2;
        if (ncap > (128u << 20)) { f->arena_overflow = true; return ref; }
        uint8_t *na = (uint8_t *)realloc(f->arena, ncap);
        if (!na) { f->arena_overflow = true; return ref; }
        f->arena = na;
        f->arena_cap = ncap;
    }
    memcpy(f->arena + align_off, src, size);
    f->arena_used = align_off + size;
    ref.off = (uint32_t)align_off;
    ref.size = (uint32_t)size;
    return ref;
}

// Deduplicate identical (guest addr, size) VB snapshots within a single frame.
// Static mesh vertex pools (often 2-8 MB) are shared across dozens of draws;
// copying each pool once cuts arena usage by 20x and avoids silent VB truncation.
static WgpuSliceRef frame_alloc_copy_vb(WgpuFrame *f, uint64_t addr, uint32_t size) {
    for (uint32_t i = 0; i < f->num_dedup; i++) {
        if (f->dedup[i].addr == addr && f->dedup[i].size >= size) {
            WgpuSliceRef r = f->dedup[i].ref;
            r.size = size;
            return r;
        }
    }
    WgpuSliceRef r = frame_alloc_copy(f, G2H((uint32_t)addr), (size_t)size);
    if (r.size && f->num_dedup < FRAME_DEDUP_MAX) {
        f->dedup[f->num_dedup++] = (WgpuDedupEntry){addr, size, r};
    }
    return r;
}

static WgpuFrameOp *frame_push_op(WgpuFrame *f, uint8_t kind) {
    if (f->num_ops >= 4096) return NULL;
    if (f->num_ops == f->cap_ops) {
        uint32_t ncap = f->cap_ops ? f->cap_ops * 2 : 256;
        WgpuFrameOp *no = (WgpuFrameOp *)realloc(f->ops, ncap * sizeof(*no));
        if (!no) return NULL;
        f->ops = no;
        f->cap_ops = ncap;
    }
    WgpuFrameOp *op = &f->ops[f->num_ops++];
    memset(op, 0, sizeof(*op));
    op->kind = kind;
    return op;
}

static bool guest_ok(uint64_t addr, uint64_t size) {
    return addr && addr < GUEST_SPACE && size <= GUEST_SPACE - addr;
}

static void record_draw(CmdRec *r, bool indexed) {
    if (!g_wgpu.ds.program || !g_wgpu.ds.render_enable) return;
    wgpu_queue_program_translate(g_wgpu.ds.program);

    WgpuFrameOp *op = frame_push_op(&g_rec_frame, FOP_DRAW);
    if (!op) return;
    op->indexed = indexed;
    op->mode = (uint32_t)r->x[0];
    op->program = g_wgpu.ds.program;
    op->ncolor = (uint8_t)(g_wgpu.ds.rt_count > 8 ? 8 : g_wgpu.ds.rt_count);
    op->rt0 = op->ncolor ? (NvnTexture *)(uintptr_t)g_wgpu.ds.rt_tex[0] : NULL;
    op->depth = (NvnTexture *)(uintptr_t)g_wgpu.ds.depth_tex;
    memcpy(op->viewport, g_wgpu.ds.viewport, sizeof(op->viewport));
    memcpy(op->scissor, g_wgpu.ds.scissor, sizeof(op->scissor));
    memcpy(op->depth_range, g_wgpu.ds.depth_range, sizeof(op->depth_range));
    op->nattrib = g_wgpu.ds.nattrib > 16 ? 16 : g_wgpu.ds.nattrib;
    memcpy(op->attrib, g_wgpu.ds.attrib, (size_t)op->nattrib * 4);
    op->nstream = g_wgpu.ds.nstream > 16 ? 16 : g_wgpu.ds.nstream;
    memcpy(op->stream, g_wgpu.ds.stream, (size_t)op->nstream * 8);
    memcpy(op->color_state, g_wgpu.ds.color_state, 4);
    memcpy(op->blend, g_wgpu.ds.blend, sizeof(op->blend));
    memcpy(op->blend_color, g_wgpu.ds.blend_color, sizeof(op->blend_color));
    op->channel_mask = g_wgpu.ds.channel_mask;
    memcpy(op->ds, g_wgpu.ds.ds, 8);
    memcpy(op->poly, g_wgpu.ds.poly, 4);
    memcpy(op->poly_offset, g_wgpu.ds.poly_offset, sizeof(op->poly_offset));
    op->alpha_ref = g_wgpu.ds.alpha_ref;

    if (indexed) {
        op->idx_type = (uint8_t)r->x[1];
        op->count = (uint32_t)r->x[2];
        uint64_t ib_addr = r->x[3];
        op->base_vertex = (int32_t)r->x[4];
        op->base_instance = (uint32_t)r->x[5];
        op->instances = r->x[6] ? (uint32_t)r->x[6] : 1u;
        uint32_t elem_sz = op->idx_type == 0 ? 1u : (op->idx_type == 1 ? 2u : 4u);
        uint64_t ib_bytes = (uint64_t)op->count * elem_sz;
        if (ib_bytes > 0 && ib_bytes <= (4u << 20) && guest_ok(ib_addr, ib_bytes)) {
            if (op->idx_type == 0) {
                // Widen u8 indices to u16 (WebGPU has no Uint8 index format).
                uint32_t n = op->count;
                const uint8_t *src = (const uint8_t *)G2H((uint32_t)ib_addr);
                uint16_t *tmp = (uint16_t *)malloc((size_t)n * 2);
                if (tmp) {
                    for (uint32_t k = 0; k < n; k++) tmp[k] = src[k];
                    op->ib = frame_alloc_copy(&g_rec_frame, tmp, (size_t)n * 2);
                    op->idx_type = 1;
                    free(tmp);
                }
            } else {
                op->ib = frame_alloc_copy(&g_rec_frame, G2H((uint32_t)ib_addr), (size_t)ib_bytes);
            }
        }
    } else {
        op->first = (uint32_t)r->x[1];
        op->count = (uint32_t)r->x[2];
        op->base_instance = (uint32_t)r->x[3];
        op->instances = r->x[4] ? (uint32_t)r->x[4] : 1u;
    }

    // Snapshot active vertex buffers (deduplicated per frame so multi-MB pools are copied once).
    for (int s = 0; s < 16; s++) {
        uint64_t va = g_wgpu.ds.vbuf_addr[s];
        uint64_t vsz = g_wgpu.ds.vbuf_size[s];
        if (!va || !vsz) continue;
        if (vsz > (16u << 20)) vsz = (16u << 20);
        if (guest_ok(va, vsz)) {
            op->vb[s] = frame_alloc_copy_vb(&g_rec_frame, va, (uint32_t)vsz);
        }
    }

    // Snapshot bound uniform buffers for VS (0) & FS (1)
    for (int st = 0; st < 2; st++) {
        for (int u = 0; u < 18; u++) {
            uint64_t ua = g_wgpu.ds.ubuf_addr[st][u];
            uint64_t usz = g_wgpu.ds.ubuf_size[st][u];
            if (!ua || !usz) continue;
            if (usz > 65536) usz = 65536;
            if (guest_ok(ua, usz)) {
                op->ubuf[st][u] = frame_alloc_copy(&g_rec_frame, G2H((uint32_t)ua), (size_t)usz);
            }
        }
    }

    // Resolve bound texture & sampler descriptors at submit time
    for (int st = 0; st < 2; st++) {
        for (int t = 0; t < 32; t++) {
            uint64_t h = g_wgpu.ds.tex_handle[st][t];
            if (!h) continue;
            uint32_t tic = (uint32_t)(h & 0xFFFFFu);
            uint32_t tsc = (uint32_t)((h >> 20) & 0xFFFu);
            if (g_wgpu.ds.tpool && tic < (uint32_t)g_wgpu.ds.tpool->count) {
                NvnTexture *cand = ((NvnTexEntry *)g_wgpu.ds.tpool->entries)[tic].tex;
                if (cand && cand->width > 0 && cand->width <= 8192 && cand->height > 0 && cand->height <= 8192) {
                    op->tex[st][t] = cand;
                }
            }
            if (g_wgpu.ds.spool && tsc < (uint32_t)g_wgpu.ds.spool->count) {
                op->samp[st][t] = &((NvnSamplerDesc *)g_wgpu.ds.spool->entries)[tsc];
            }
        }
    }
}

static void exec_cmd_list(uint64_t addr, int depth) {
    if (depth > 8 || !addr) return;
    uint64_t cur = addr;
    for (int guard = 0; guard < 65536; guard++) {
        CmdRec *r = cmd_rec(cur);
        if (!r || r->op == CMD_END) break;

        switch (r->op) {
            case CMD_JUMP:
                cur = r->x[0];
                continue;
            case CMD_CALL: {
                const uint64_t *h = (const uint64_t *)r->extra;
                uint64_t max_h = (r->size - sizeof(*r)) / 8;
                for (uint64_t i = 0; i < r->x[0] && i < max_h; i++) {
                    exec_cmd_list(h[i], depth + 1);
                }
                break;
            }
            case CMD_BIND_PROGRAM:
                g_wgpu.ds.program = (const NvnProgram *)(uintptr_t)r->x[0];
                break;
            case CMD_BIND_BLEND: {
                const uint8_t *b = r->extra;
                memcpy(g_wgpu.ds.blend[b[0] & 7], b, 8);
                break;
            }
            case CMD_BIND_CHANNEL_MASK:
                memcpy(&g_wgpu.ds.channel_mask, r->extra, 4);
                break;
            case CMD_BIND_COLOR:
                memcpy(g_wgpu.ds.color_state, r->extra, 4);
                break;
            case CMD_BIND_DEPTH_STENCIL:
                memcpy(g_wgpu.ds.ds, r->extra, 8);
                break;
            case CMD_BIND_POLYGON:
                memcpy(g_wgpu.ds.poly, r->extra, 4);
                break;
            case CMD_BIND_VERTEX_ATTRIB:
                g_wgpu.ds.nattrib = r->x[0] > 16 ? 16 : (int)r->x[0];
                memcpy(g_wgpu.ds.attrib, r->extra, (size_t)g_wgpu.ds.nattrib * 4);
                break;
            case CMD_BIND_VERTEX_STREAM:
                g_wgpu.ds.nstream = r->x[0] > 16 ? 16 : (int)r->x[0];
                memcpy(g_wgpu.ds.stream, r->extra, (size_t)g_wgpu.ds.nstream * 8);
                break;
            case CMD_BIND_VERTEX_BUFFERS:
                for (uint64_t i = 0; i < r->x[1] && r->x[0] + i < 16; i++) {
                    const uint64_t *br = (const uint64_t *)(r->extra + i * 16);
                    g_wgpu.ds.vbuf_addr[r->x[0] + i] = br[0];
                    g_wgpu.ds.vbuf_size[r->x[0] + i] = br[1];
                }
                break;
            case CMD_BIND_UNIFORM_BUFFERS:
                for (uint64_t i = 0; i < r->x[2] && r->x[1] + i < 18 && r->x[0] < 6; i++) {
                    const uint64_t *br = (const uint64_t *)(r->extra + i * 16);
                    g_wgpu.ds.ubuf_addr[r->x[0]][r->x[1] + i] = br[0];
                    g_wgpu.ds.ubuf_size[r->x[0]][r->x[1] + i] = br[1];
                }
                break;
            case CMD_BIND_TEXTURES:
                for (uint64_t i = 0; i < r->x[2] && r->x[1] + i < 32 && r->x[0] < 6; i++) {
                    memcpy(&g_wgpu.ds.tex_handle[r->x[0]][r->x[1] + i], r->extra + i * 8, 8);
                }
                break;
            case CMD_SET_TEXTURE_POOL:
                g_wgpu.ds.tpool = (NvnDescPool *)(uintptr_t)r->x[0];
                break;
            case CMD_SET_SAMPLER_POOL:
                g_wgpu.ds.spool = (NvnDescPool *)(uintptr_t)r->x[0];
                break;
            case CMD_SET_RENDER_TARGETS: {
                const RtRec *rt = (const RtRec *)r->extra;
                int ncolor = r->x[0] > 8 ? 8 : (int)r->x[0];
                g_wgpu.ds.rt_count = ncolor;
                for (int i = 0; i < 8; i++) {
                    g_wgpu.ds.rt_tex[i] = (i < ncolor) ? rt->tex[i] : 0;
                }
                g_wgpu.ds.depth_tex = rt->depth;
                break;
            }
            case CMD_SET_VIEWPORTS:
                if (r->size >= sizeof(CmdRec) + 16) memcpy(g_wgpu.ds.viewport, r->extra, 16);
                break;
            case CMD_SET_SCISSORS:
                if (r->size >= sizeof(CmdRec) + 16) memcpy(g_wgpu.ds.scissor, r->extra, 16);
                break;
            case CMD_SET_DEPTH_RANGES:
                if (r->size >= sizeof(CmdRec) + 8) memcpy(g_wgpu.ds.depth_range, r->extra, 8);
                break;
            case CMD_SET_POLYGON_OFFSET:
                memcpy(g_wgpu.ds.poly_offset, r->f, sizeof(g_wgpu.ds.poly_offset));
                break;
            case CMD_SET_BLEND_COLOR:
                if (r->size >= sizeof(CmdRec) + 16) memcpy(g_wgpu.ds.blend_color, r->extra, 16);
                break;
            case CMD_SET_ALPHA_REF:
                g_wgpu.ds.alpha_ref = r->f[0];
                break;
            case CMD_SET_RENDER_ENABLE:
                g_wgpu.ds.render_enable = r->x[0] != 0;
                break;
            case CMD_SET_DEPTH_CLAMP:
                g_wgpu.ds.depth_clamp = r->x[0] != 0;
                break;
            case CMD_CLEAR_COLOR:
                if (r->size >= sizeof(CmdRec) + 16) {
                    const float *rgba = (const float *)r->extra;
                    g_wgpu.last_clear[0] = rgba[0];
                    g_wgpu.last_clear[1] = rgba[1];
                    g_wgpu.last_clear[2] = rgba[2];
                    g_wgpu.last_clear[3] = rgba[3];
                    g_wgpu.has_clear = true;
                    WgpuFrameOp *op = frame_push_op(&g_rec_frame, FOP_CLEAR);
                    if (op) {
                        op->rt0 = (NvnTexture *)(uintptr_t)g_wgpu.ds.rt_tex[0];
                        memcpy(op->clear_rgba, rgba, 16);
                    }
                    if (g_wgpu.clears < 6) {
                        LOG("[webgpu] clear #%llu rgba=(%.3f, %.3f, %.3f, %.3f) rt0=%llx\n",
                            (unsigned long long)g_wgpu.clears,
                            rgba[0], rgba[1], rgba[2], rgba[3],
                            (unsigned long long)g_wgpu.ds.rt_tex[0]);
                    }
                }
                g_wgpu.clears++;
                break;
            case CMD_CLEAR_DEPTH_STENCIL: {
                WgpuFrameOp *op = frame_push_op(&g_rec_frame, FOP_CLEAR_DEPTH);
                if (op) {
                    op->depth = (NvnTexture *)(uintptr_t)g_wgpu.ds.depth_tex;
                    op->clear_depth = r->f[0];
                }
                g_wgpu.clears++;
                break;
            }
            case CMD_DRAW_ARRAYS:
                if (g_wgpu.ds.render_enable) {
                    g_wgpu.draws++;
                    record_draw(r, false);
                }
                break;
            case CMD_DRAW_ELEMENTS:
                if (g_wgpu.ds.render_enable) {
                    g_wgpu.draws++;
                    record_draw(r, true);
                }
                break;
            case CMD_DRAW_ARRAYS_INDIRECT:
            case CMD_DRAW_ELEMENTS_INDIRECT:
            case CMD_DRAW_TEXTURE:
                g_wgpu.draws++;
                break;
            case CMD_DISPATCH:
            case CMD_DISPATCH_INDIRECT:
                g_wgpu.dispatches++;
                break;
            case CMD_UPDATE_UNIFORM_BUFFER:
                if (r->x[3] <= r->size - sizeof(*r) && guest_ok(r->x[0] + r->x[2], r->x[3])) {
                    memcpy(G2H((uint32_t)(r->x[0] + r->x[2])), r->extra, (size_t)r->x[3]);
                }
                break;
            case CMD_COPY_BUFFER_TO_BUFFER:
                if (guest_ok(r->x[0], r->x[2]) && guest_ok(r->x[1], r->x[2])) {
                    memmove(G2H((uint32_t)r->x[1]), G2H((uint32_t)r->x[0]), (size_t)r->x[2]);
                }
                g_wgpu.copies++;
                break;
            case CMD_COPY_BUFFER_TO_TEXTURE:
            case CMD_COPY_TEXTURE_TO_BUFFER:
            case CMD_COPY_TEXTURE_TO_TEXTURE:
            case CMD_DOWNSAMPLE:
                g_wgpu.copies++;
                break;
            case CMD_FENCE_SYNC: {
                NvnSync *sync = (NvnSync *)(uintptr_t)r->x[0];
                if (sync) {
                    sync->seq = g_wgpu.fence_seq + 1;
                    sync->signaled = 1;
                }
                break;
            }
            default:
                break;
        }
        cur += r->size;
    }
}

static atomic_uint_fast64_t g_present_req_seq;
static atomic_uint_fast64_t g_present_done_seq;
static _Atomic(NvnTexture *) g_present_tex;

void backend_execute(uint64_t handle) {
    g_wgpu.cmd_lists++;
    exec_cmd_list(handle, 0);
    g_wgpu.fence_seq++;
    if (g_wgpu.cmd_lists <= 4 || (g_wgpu.cmd_lists & 255) == 0) {
        LOG("[webgpu] cmd_list #%llu (draws=%llu, clears=%llu, copies=%llu, prog=%llu, ops=%u)\n",
            (unsigned long long)g_wgpu.cmd_lists,
            (unsigned long long)g_wgpu.draws,
            (unsigned long long)g_wgpu.clears,
            (unsigned long long)g_wgpu.copies,
            (unsigned long long)g_wgpu.programs_created,
            g_rec_frame.num_ops);
    }
}

void backend_present(NvnTexture *tex) {
    g_present_count++;
    atomic_store(&g_present_tex, tex);
    uint64_t seq = atomic_fetch_add(&g_present_req_seq, 1) + 1;

    pthread_mutex_lock(&g_frame_lock);
    g_rec_frame.has_data = true;
    WgpuFrame tmp = g_ready_frame;
    g_ready_frame = g_rec_frame;
    g_rec_frame = tmp;
    frame_reset(&g_rec_frame);
    pthread_mutex_unlock(&g_frame_lock);

    if (seq == 1) {
        LOG("[webgpu] FIRST PRESENT requested (ready=%d, tex=%p, %ux%u)\n",
            (int)g_wgpu.ready, (void *)tex, tex ? tex->width : 0, tex ? tex->height : 0);
    }
    plat_sleep_until_ns(plat_now_ns() + 16666667ull);
}

static WGPUTexture g_discard_scratch_tex[4];
static WGPUTextureView g_discard_scratch_view[4];
static uint32_t g_discard_scratch_w[4], g_discard_scratch_h[4];

static WGPUTextureView get_discard_scratch_view(uint32_t w, uint32_t h) {
    if (!g_wgpu.device || !w || !h) return NULL;
    for (int i = 0; i < 4; i++) {
        if (g_discard_scratch_view[i] && g_discard_scratch_w[i] == w && g_discard_scratch_h[i] == h) {
            return g_discard_scratch_view[i];
        }
    }
    for (int i = 0; i < 4; i++) {
        if (!g_discard_scratch_tex[i]) {
            WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
            td.size = (WGPUExtent3D){w, h, 1};
            td.mipLevelCount = 1;
            td.sampleCount = 1;
            td.dimension = WGPUTextureDimension_2D;
            td.format = WGPUTextureFormat_RGBA8Unorm;
            td.usage = WGPUTextureUsage_RenderAttachment;
            g_discard_scratch_tex[i] = wgpuDeviceCreateTexture(g_wgpu.device, &td);
            if (g_discard_scratch_tex[i]) {
                g_discard_scratch_view[i] = wgpuTextureCreateView(g_discard_scratch_tex[i], NULL);
                g_discard_scratch_w[i] = w;
                g_discard_scratch_h[i] = h;
                return g_discard_scratch_view[i];
            }
            break;
        }
    }
    return NULL;
}

static bool stage_needs_rt_snap(const WgpuFrameOp *op, const WgpuProgram *wp, int stage_idx, NvnTexture *cur_rt) {
    if (!cur_rt) return false;
    for (int i = 0; i < wp->ntex[stage_idx]; i++) {
        const ShaderTexture *st = &wp->tex[stage_idx][i];
        if (st->shadow || st->type != TEXTYPE_2D) continue;
        int slot = ((int)st->handle_offset - 0x20) / 8;
        NvnTexture *nt = (slot >= 0 && slot < 32) ? op->tex[stage_idx][slot] : NULL;
        if (nt == cur_rt) return true;
    }
    return false;
}

static void wgpu_rt_snapshot(WGPUCommandEncoder enc, WgpuTexture *rwt) {
    if (!enc || !rwt || !rwt->texture || rwt->is_depth) return;
    if (!rwt->snap_tex) {
        WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
        td.size = (WGPUExtent3D){rwt->width, rwt->height, 1};
        td.mipLevelCount = 1;
        td.sampleCount = 1;
        td.dimension = WGPUTextureDimension_2D;
        td.format = rwt->format;
        td.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
        rwt->snap_tex = wgpuDeviceCreateTexture(g_wgpu.device, &td);
        if (rwt->snap_tex) rwt->snap_view = wgpuTextureCreateView(rwt->snap_tex, NULL);
    }
    if (!rwt->snap_tex) return;
    WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    src.texture = rwt->texture;
    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture = rwt->snap_tex;
    WGPUExtent3D ext = {rwt->width, rwt->height, 1};
    wgpuCommandEncoderCopyTextureToTexture(enc, &src, &dst, &ext);
}

static bool stage_needs_depth_float(const WgpuFrameOp *op, const WgpuProgram *wp, int stage_idx,
                                    NvnTexture *cur_rt, NvnTexture *cur_depth, WgpuTexture **out_dwt) {
    for (int i = 0; i < wp->ntex[stage_idx]; i++) {
        const ShaderTexture *st = &wp->tex[stage_idx][i];
        if (st->shadow || st->type != TEXTYPE_2D) continue;
        int slot = ((int)st->handle_offset - 0x20) / 8;
        NvnTexture *nt = (slot >= 0 && slot < 32) ? op->tex[stage_idx][slot] : NULL;
        if (!nt || nt == cur_rt || nt == cur_depth) continue;
        WgpuTexture *wt = wgpu_tex_get(nt);
        if (wt && wt->is_depth && wt->depth_sample_view && wt->depth_float_dirty) {
            if (out_dwt) *out_dwt = wt;
            return true;
        }
    }
    return false;
}

// Build a WGPUBindGroup for one stage (0=VS, 1=FS) matching wp->bgl[stage_idx].
static WGPUBindGroup build_stage_bg(const WgpuFrameOp *op, const WgpuProgram *wp, int stage_idx, const uint8_t *arena,
                                    NvnTexture *cur_rt, NvnTexture *cur_depth) {
    if (!wp->bgl[stage_idx]) return NULL;
    WGPUBindGroupEntry entries[64];
    size_t n = 0;

    for (int i = 0; i < 18 && n < 64; i++) {
        if (!(wp->cbuf_mask[stage_idx] & (1u << i))) continue;
        bool is_ssbo = (wp->cbuf_storage_mask[stage_idx] & (1u << i)) != 0;
        WGPUBufferUsage b_usage = is_ssbo ? WGPUBufferUsage_Storage : WGPUBufferUsage_Uniform;
        WGPUBuffer buf = is_ssbo ? g_zero_ssbo : g_zero_ubo;
        uint64_t off = 0;
        uint64_t sz = (uint64_t)wp->cbuf_nvec[stage_idx][i] * 16u;
        if (sz == 0) sz = 256;
        if (sz > 65536) sz = 65536;

        if (i == 1 && op->program) {
            // Shader compiler constants stored after the shader code (matches vulkan/exec.c:3709)
            const NvnShaderStage *ss = &op->program->stages[stage_idx];
            uint64_t copy_n = ss->const_size ? ss->const_size : 16;
            uint64_t csz = copy_n < sz ? sz : copy_n;
            if (csz <= 65536 && guest_ok(ss->code_addr + ss->const_offset, copy_n)) {
                WgpuBufferSlice bs = wgpu_buf_upload_padded(
                    G2H((uint32_t)(ss->code_addr + ss->const_offset)), copy_n, csz, b_usage, 256);
                if (bs.buffer) { buf = bs.buffer; off = bs.offset; sz = csz; }
            }
        } else if (i >= 3) {
            // Hardware cbuf k maps to NVN uniform buffer slot k - 3 (matches vulkan/exec.c:3717)
            int uidx = i - 3;
            const WgpuSliceRef *sr = (uidx < 18) ? &op->ubuf[stage_idx][uidx] : NULL;
            if (sr && sr->size > 0 && arena) {
                uint64_t upload_sz = sr->size > sz ? sr->size : sz;
                if (upload_sz <= 65536) {
                    WgpuBufferSlice bs = wgpu_buf_upload_padded(
                        arena + sr->off, sr->size, upload_sz, b_usage, 256);
                    if (bs.buffer) { buf = bs.buffer; off = bs.offset; sz = upload_sz; }
                }
            }
        }
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = (uint32_t)i;
        entries[n].buffer = buf;
        entries[n].offset = off;
        entries[n].size = sz;
        n++;
    }
    if (wp->uses_rscale[stage_idx] && n < 64) {
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = 18;
        entries[n].buffer = g_rscale_ubo;
        entries[n].offset = 0;
        entries[n].size = 67 * 16;
        n++;
    }
    if (wp->uses_tint[stage_idx] && n < 64) {
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = 19;
        entries[n].buffer = g_tint_ubo;
        entries[n].offset = 0;
        entries[n].size = 32;
        n++;
    }
    if (wp->uses_alpha_ref[stage_idx] && n < 64) {
        float ar[4] = {op->alpha_ref, 0.0f, 0.0f, 0.0f};
        WgpuBufferSlice bs = wgpu_buf_upload(ar, sizeof(ar), WGPUBufferUsage_Storage, 256);
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = ALPHA_REF_BUFFER_INDEX;
        entries[n].buffer = bs.buffer ? bs.buffer : g_alpha_ref_ubo;
        entries[n].offset = bs.buffer ? bs.offset : 0;
        entries[n].size = 16;
        n++;
    }
        uint32_t dummy_mask = 0;
        for (int i = 0; i < wp->ntex[stage_idx] && n + 1 < 64; i++) {
            const ShaderTexture *st = &wp->tex[stage_idx][i];
            int slot = ((int)st->handle_offset - 0x20) / 8;
            NvnTexture *nt = (slot >= 0 && slot < 32) ? op->tex[stage_idx][slot] : NULL;
            NvnSamplerDesc *ns = (slot >= 0 && slot < 32) ? op->samp[stage_idx][slot] : NULL;
            WGPUTextureViewDimension expect_dim = WGPUTextureViewDimension_2D;
            switch (st->type) {
                case TEXTYPE_1D:         expect_dim = WGPUTextureViewDimension_1D; break;
                case TEXTYPE_3D:         expect_dim = WGPUTextureViewDimension_3D; break;
                case TEXTYPE_CUBE:       expect_dim = WGPUTextureViewDimension_Cube; break;
                case TEXTYPE_2D_ARRAY:   expect_dim = WGPUTextureViewDimension_2DArray; break;
                case TEXTYPE_CUBE_ARRAY: expect_dim = WGPUTextureViewDimension_CubeArray; break;
                default:                 expect_dim = WGPUTextureViewDimension_2D; break;
            }
            WGPUTextureView tv = dummy_view_for(st->type, st->shadow);
            WGPUSampler sp = st->shadow ? g_dummy_cmp_samp : g_dummy_samp;
            bool used_real = false;
            if (nt && nt != cur_depth) {
                WgpuTexture *wt = wgpu_tex_get(nt);
                if (wt) {
                    if (nt == cur_rt) {
                        if (!wt->is_depth && !st->shadow && expect_dim == WGPUTextureViewDimension_2D && wt->snap_view) {
                            tv = wt->snap_view;
                            used_real = true;
                        }
                    } else {
                        if (!wt->is_depth && !wt->is_rt) wgpu_tex_sync(nt, wt, g_wgpu.frames);
                        if (wt->is_depth) {
                            if (st->shadow && expect_dim == WGPUTextureViewDimension_2D && wt->depth_sample_view) {
                                tv = wt->depth_sample_view;
                                used_real = true;
                            } else if (!st->shadow && expect_dim == WGPUTextureViewDimension_2D && wt->depth_float_view) {
                                tv = wt->depth_float_view;
                                used_real = true;
                            }
                        } else if (!st->shadow && !wt->is_uint && !wt->is_sint &&
                                   wt->view && wt->view_dim == expect_dim) {
                            tv = wt->view;
                            used_real = true;
                        }
                    }
                }
            }
            if (!used_real) dummy_mask |= (1u << i);
            if (ns) {
                WGPUSampler ms = st->shadow ? wgpu_sampler_get_cmp(ns) : wgpu_sampler_get(ns);
                if (ms) sp = ms;
            }
            memset(&entries[n], 0, sizeof(entries[n]));
            entries[n].binding = (uint32_t)(32 + i);
            entries[n].textureView = tv;
            n++;

            memset(&entries[n], 0, sizeof(entries[n]));
            entries[n].binding = (uint32_t)(96 + i);
            entries[n].sampler = sp;
            n++;
        }
        (void)dummy_mask;

    WGPUBindGroupDescriptor bgd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgd.layout = wp->bgl[stage_idx];
    bgd.entryCount = n;
    bgd.entries = n ? entries : NULL;
    return wgpuDeviceCreateBindGroup(g_wgpu.device, &bgd);
}

extern uint32_t wgpu_d2f_call_count(void);
extern void wgpu_dump_program_wgsl(const NvnProgram *p, uint64_t attr_kind_key, const char *tag);

extern void wgpu_dump_fs_alpha_wgsl(const NvnProgram *p, uint64_t attr_kind_key, uint8_t alpha_func, const char *tag);

static bool fmt_has_stencil(WGPUTextureFormat fmt) {
    return fmt == WGPUTextureFormat_Depth24PlusStencil8 ||
           fmt == WGPUTextureFormat_Depth32FloatStencil8 ||
           fmt == WGPUTextureFormat_Stencil8;
}

static uint32_t g_skip_nrt, g_skip_gmem, g_skip_fdepth, g_skip_pipe, g_skip_bg, g_skip_vb, g_skip_ib;

static uint32_t replay_frame(WGPUCommandEncoder enc, const WgpuFrame *f, NvnTexture *present_tex,
                             WGPUTextureView swap_view, uint32_t swap_w, uint32_t swap_h) {
    (void)present_tex;
    uint32_t drawn = 0;
    WGPURenderPassEncoder rp = NULL;
    NvnTexture *cur_rt = NULL;
    NvnTexture *cur_depth = NULL;
    bool cur_depth_only = false;
    bool cur_scratch_color = false;
    WGPUTextureFormat cur_fmt = g_wgpu.surface_format;
    WGPUTextureFormat cur_dfmt = WGPUTextureFormat_Undefined;
    uint32_t cur_w = swap_w, cur_h = swap_h;
    NvnTexture *pending_clear_depth_tex = NULL;
    float pending_clear_depth_val = 1.0f;

    struct { uint32_t off, size; WgpuBufferSlice slice; } gpu_vb_cache[FRAME_DEDUP_MAX];
    uint32_t gpu_vb_ncache = 0;

    for (uint32_t i = 0; i < f->num_ops; i++) {
        const WgpuFrameOp *op = &f->ops[i];
        if (op->kind == FOP_CLEAR_DEPTH) {
            if (op->depth) {
                pending_clear_depth_tex = op->depth;
                pending_clear_depth_val = op->clear_depth;
                if (rp && cur_depth == op->depth) {
                    wgpuRenderPassEncoderEnd(rp);
                    wgpuRenderPassEncoderRelease(rp);
                    rp = NULL;
                }
            }
            continue;
        }
        if (op->kind == FOP_CLEAR) {
            if (rp) { wgpuRenderPassEncoderEnd(rp); wgpuRenderPassEncoderRelease(rp); rp = NULL; }
            WGPUTextureView view = swap_view;
            cur_rt = op->rt0;
            cur_depth = NULL;
            cur_depth_only = false;
            cur_scratch_color = false;
            cur_fmt = g_wgpu.surface_format;
            cur_dfmt = WGPUTextureFormat_Undefined;
            cur_w = swap_w; cur_h = swap_h;
            if (op->rt0) {
                WgpuTexture *wt = wgpu_tex_get(op->rt0);
                if (wt && wt->view && !wt->is_depth) {
                    wt->uploaded = true; // GPU-rendered target: never overwrite from guest RAM
                    wt->is_rt = true;
                    view = wt->view;
                    cur_fmt = wt->format;
                    cur_w = wt->width; cur_h = wt->height;
                }
            }
            WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            ca.view = view;
            ca.loadOp = WGPULoadOp_Clear;
            ca.storeOp = WGPUStoreOp_Store;
            ca.clearValue = (WGPUColor){op->clear_rgba[0], op->clear_rgba[1], op->clear_rgba[2], op->clear_rgba[3]};
            WGPURenderPassDescriptor rpd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            rpd.colorAttachmentCount = 1;
            rpd.colorAttachments = &ca;
            rp = wgpuCommandEncoderBeginRenderPass(enc, &rpd);
            continue;
        }
        if (op->kind != FOP_DRAW || !op->program || op->count == 0) continue;
        bool depth_only = (op->ncolor == 0);
        uint64_t ak = wgpu_attr_kind_key(op->attrib, op->nattrib);
        uint8_t af = op->color_state[2];
        const WgpuProgram *wp = wgpu_program_get_variant(op->program, ak, af);
        if (!wp || !wp->vs || (!depth_only && !wp->fs) || !wp->pipe_layout) { g_skip_pipe++; continue; }
        bool need_frag_discard = depth_only && wp->fs && (wp->fs_uses_discard || (af >= 1 && af <= 7) || wp->fs_writes_depth);
        bool eff_depth_only = depth_only && !need_frag_discard;
        if (!depth_only) {
            int nrt = 0;
            for (int rt = 0; rt < 8; rt++) if ((wp->fs_rt_mask >> (rt * 4)) & 0xF) nrt++;
            if (nrt > 1) { g_skip_nrt++; continue; }
        }
        if (wp->uses_gmem[0] || wp->uses_gmem[1]) { g_skip_gmem++; continue; }

        NvnTexture *want_rt = depth_only ? NULL : op->rt0;
        NvnTexture *want_depth = op->depth;
        WgpuTexture *dwt = want_depth ? wgpu_tex_get(want_depth) : NULL;
        WgpuTexture *rwt = want_rt ? wgpu_tex_get(want_rt) : NULL;
        if (depth_only) {
            if (!dwt || !dwt->is_depth || !dwt->view) continue;
        }
        uint32_t want_w = depth_only ? dwt->width : ((rwt && rwt->view && !rwt->is_depth) ? rwt->width : swap_w);
        uint32_t want_h = depth_only ? dwt->height : ((rwt && rwt->view && !rwt->is_depth) ? rwt->height : swap_h);
        if (!depth_only && dwt && (!dwt->is_depth || !dwt->view || dwt->width != want_w || dwt->height != want_h)) {
            want_depth = NULL;
            dwt = NULL;
        }
        if (!depth_only && wp->fs_writes_depth && !dwt) { g_skip_fdepth++; continue; }
        if (need_frag_discard && !get_discard_scratch_view(want_w, want_h)) {
            need_frag_discard = false;
            eff_depth_only = true;
            if (wp->fs_writes_depth) continue;
        }

        // If any bound texture is a dirty depth buffer sampled as float, mirror it to R32Float outside the render pass.
        if (!depth_only) {
            for (int st_i = 0; st_i < 2; st_i++) {
                WgpuTexture *copy_dwt = NULL;
                while (stage_needs_depth_float(op, wp, st_i, want_rt, want_depth, &copy_dwt) && copy_dwt) {
                    if (rp) { wgpuRenderPassEncoderEnd(rp); wgpuRenderPassEncoderRelease(rp); rp = NULL; }
                    wgpu_depth_to_float(enc, copy_dwt);
                }
            }
            // If this draw samples the active color target itself, snapshot it outside the render pass
            // instead of falling back to the 1x1 white dummy texture (which caused bloom/fog blowout!).
            if (rwt && (stage_needs_rt_snap(op, wp, 0, want_rt) || stage_needs_rt_snap(op, wp, 1, want_rt))) {
                if (rp) { wgpuRenderPassEncoderEnd(rp); wgpuRenderPassEncoderRelease(rp); rp = NULL; }
                wgpu_rt_snapshot(enc, rwt);
            }
        }

        // Ensure render pass targets (want_rt, want_depth, eff_depth_only, need_frag_discard)
        if (!rp || cur_rt != want_rt || cur_depth != want_depth || cur_depth_only != eff_depth_only || cur_scratch_color != need_frag_discard) {
            if (rp) { wgpuRenderPassEncoderEnd(rp); wgpuRenderPassEncoderRelease(rp); rp = NULL; }
            cur_rt = want_rt;
            cur_depth = want_depth;
            cur_depth_only = eff_depth_only;
            cur_scratch_color = need_frag_discard;
            cur_fmt = eff_depth_only ? WGPUTextureFormat_Undefined : (need_frag_discard ? WGPUTextureFormat_RGBA8Unorm : g_wgpu.surface_format);
            cur_dfmt = dwt ? dwt->format : WGPUTextureFormat_Undefined;
            cur_w = want_w; cur_h = want_h;

            WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
            WGPURenderPassDescriptor rpd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
            if (need_frag_discard) {
                ca.view = get_discard_scratch_view(want_w, want_h);
                ca.loadOp = WGPULoadOp_Clear;
                ca.storeOp = WGPUStoreOp_Discard;
                ca.clearValue = (WGPUColor){0, 0, 0, 0};
                rpd.colorAttachmentCount = 1;
                rpd.colorAttachments = &ca;
            } else if (!eff_depth_only) {
                WGPUTextureView view = swap_view;
                if (rwt && rwt->view && !rwt->is_depth) {
                    rwt->uploaded = true;
                    rwt->is_rt = true;
                    view = rwt->view;
                    cur_fmt = rwt->format;
                }
                ca.view = view;
                ca.loadOp = WGPULoadOp_Load;
                ca.storeOp = WGPUStoreOp_Store;
                rpd.colorAttachmentCount = 1;
                rpd.colorAttachments = &ca;
            }
            WGPURenderPassDepthStencilAttachment dsa = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
            if (dwt && dwt->view) {
                bool do_clear = (pending_clear_depth_tex == want_depth) || !dwt->uploaded;
                dwt->uploaded = true;
                if (do_clear) dwt->depth_float_dirty = true;
                dsa.view = dwt->view;
                dsa.depthLoadOp = do_clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
                dsa.depthStoreOp = WGPUStoreOp_Store;
                dsa.depthClearValue = do_clear ? pending_clear_depth_val : 1.0f;
                if (fmt_has_stencil(dwt->format)) {
                    dsa.stencilLoadOp = do_clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
                    dsa.stencilStoreOp = WGPUStoreOp_Store;
                    dsa.stencilClearValue = 0;
                }
                if (pending_clear_depth_tex == want_depth) pending_clear_depth_tex = NULL;
                rpd.depthStencilAttachment = &dsa;
            }
            rp = wgpuCommandEncoderBeginRenderPass(enc, &rpd);
        }
        if (dwt && op->ds[0] && op->ds[1]) dwt->depth_float_dirty = true;

        WGPUIndexFormat strip_fmt = WGPUIndexFormat_Undefined;
        if (op->indexed) {
            strip_fmt = (op->idx_type == 1) ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32;
        }
        uint32_t pipe_cm = need_frag_discard ? 0u : op->channel_mask;
        uint8_t zero_cs[4] = {0, 0, 0, 0};
        WGPURenderPipeline pipe = wgpu_pipeline_lookup(
            wp, op->mode, strip_fmt, op->attrib, op->nattrib, op->stream, op->nstream,
            need_frag_discard ? zero_cs : op->color_state, op->blend, pipe_cm, op->ds, op->poly,
            op->poly_offset, cur_fmt, cur_dfmt);
        if (!pipe) { g_skip_pipe++; continue; }

        WGPUBindGroup bg0 = build_stage_bg(op, wp, 0, f->arena, cur_rt, cur_depth);
        WGPUBindGroup bg1 = build_stage_bg(op, wp, 1, f->arena, cur_rt, cur_depth);
        if (!bg0 || !bg1) {
            g_skip_bg++;
            if (bg0) wgpuBindGroupRelease(bg0);
            if (bg1) wgpuBindGroupRelease(bg1);
            continue;
        }

        wgpuRenderPassEncoderSetPipeline(rp, pipe);
        if (!depth_only && (op->color_state[0] & 1)) {
            WGPUColor bc = {op->blend_color[0], op->blend_color[1], op->blend_color[2], op->blend_color[3]};
            wgpuRenderPassEncoderSetBlendConstant(rp, &bc);
        }
        wgpuRenderPassEncoderSetBindGroup(rp, 0, bg0, 0, NULL);
        wgpuRenderPassEncoderSetBindGroup(rp, 1, bg1, 0, NULL);

        // Set viewport/scissor clamped to active RT dimensions
        if (op->viewport[2] > 0.0f && op->viewport[3] > 0.0f) {
            float vx = op->viewport[0] < 0.0f ? 0.0f : op->viewport[0];
            float vy = op->viewport[1] < 0.0f ? 0.0f : op->viewport[1];
            float vw = op->viewport[2];
            float vh = op->viewport[3];
            if (vx + vw > (float)cur_w) vw = (float)cur_w - vx;
            if (vy + vh > (float)cur_h) vh = (float)cur_h - vy;
            if (vw > 0.0f && vh > 0.0f) {
                float dmin = op->depth_range[0];
                float dmax = op->depth_range[1];
                if (dmin < 0.0f) dmin = 0.0f;
                if (dmin > 1.0f) dmin = 1.0f;
                if (dmax < 0.0f) dmax = 0.0f;
                if (dmax > 1.0f) dmax = 1.0f;
                if (dmin > dmax) { float t = dmin; dmin = dmax; dmax = t; }
                wgpuRenderPassEncoderSetViewport(rp, vx, vy, vw, vh, dmin, dmax);
            }
        }
        if (op->scissor[2] > 0 && op->scissor[3] > 0) {
            uint32_t sx = op->scissor[0] < 0 ? 0u : (uint32_t)op->scissor[0];
            uint32_t sy = op->scissor[1] < 0 ? 0u : (uint32_t)op->scissor[1];
            uint32_t sw = (uint32_t)op->scissor[2];
            uint32_t sh = (uint32_t)op->scissor[3];
            if (sx < cur_w && sy < cur_h) {
                if (sx + sw > cur_w) sw = cur_w - sx;
                if (sy + sh > cur_h) sh = cur_h - sy;
                if (sw > 0 && sh > 0) wgpuRenderPassEncoderSetScissorRect(rp, sx, sy, sw, sh);
            }
        }

        // Bind vertex buffers densely matching wgpu_pipeline_lookup's stream order
        uint32_t stream_used = 0;
        for (uint32_t ai = 0; ai < 32; ai++) {
            if (!(wp->vs_attr_mask & (1u << ai))) continue;
            uint32_t a = (ai < (uint32_t)op->nattrib) ? op->attrib[ai] : 0;
            uint32_t fmt_nvn = a & 0xFF;
            uint32_t s = (a >> 8) & 0x1F;
            if (!fmt_nvn || s >= 16) continue;
            stream_used |= 1u << s;
        }
        uint32_t slot_idx = 0;
        bool vb_ok = true;
        for (uint32_t s = 0; s < 16; s++) {
            if (!(stream_used & (1u << s))) continue;
            const WgpuSliceRef *sr = &op->vb[s];
            if (sr->size == 0 || !f->arena) { vb_ok = false; g_skip_vb++; break; }
            WgpuBufferSlice bs = {NULL, 0, 0};
            for (uint32_t ci = 0; ci < gpu_vb_ncache; ci++) {
                if (gpu_vb_cache[ci].off == sr->off && gpu_vb_cache[ci].size >= sr->size) {
                    bs = gpu_vb_cache[ci].slice;
                    bs.size = sr->size;
                    break;
                }
            }
            if (!bs.buffer) {
                bs = wgpu_buf_upload(f->arena + sr->off, sr->size, WGPUBufferUsage_Vertex, 4);
                if (bs.buffer && gpu_vb_ncache < FRAME_DEDUP_MAX) {
                    gpu_vb_cache[gpu_vb_ncache].off = sr->off;
                    gpu_vb_cache[gpu_vb_ncache].size = sr->size;
                    gpu_vb_cache[gpu_vb_ncache].slice = bs;
                    gpu_vb_ncache++;
                }
            }
            if (!bs.buffer) { vb_ok = false; g_skip_vb++; break; }
            wgpuRenderPassEncoderSetVertexBuffer(rp, slot_idx, bs.buffer, bs.offset, bs.size);
            slot_idx++;
        }

        if (vb_ok) {
            if (op->indexed && op->ib.size > 0 && f->arena) {
                WGPUIndexFormat ifmt = (op->idx_type == 1) ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32;
                WgpuBufferSlice ibs = wgpu_buf_upload(f->arena + op->ib.off, op->ib.size, WGPUBufferUsage_Index, 4);
                if (ibs.buffer) {
                    wgpuRenderPassEncoderSetIndexBuffer(rp, ibs.buffer, ifmt, ibs.offset, ibs.size);
                    wgpuRenderPassEncoderDrawIndexed(rp, op->count, op->instances, 0, op->base_vertex, op->base_instance);
                    drawn++;
                } else {
                    g_skip_ib++;
                }
            } else if (!op->indexed) {
                wgpuRenderPassEncoderDraw(rp, op->count, op->instances, op->first, op->base_instance);
                drawn++;
            } else {
                g_skip_ib++;
            }
        }

        wgpuBindGroupRelease(bg0);
        wgpuBindGroupRelease(bg1);
    }

    if (rp) {
        wgpuRenderPassEncoderEnd(rp);
        wgpuRenderPassEncoderRelease(rp);
    }
    return drawn;
}

// Called from ui_tick() on the #canvas / WebGPU-owning worker thread.
void wgpu_ui_present_tick(void) {
    if (!g_wgpu.ready) return;
    wgpu_drain_program_queue();

    static uint64_t g_last_replayed_seq;
    bool new_frame = false;
    pthread_mutex_lock(&g_frame_lock);
    if (g_ready_frame.has_data) {
        WgpuFrame tmp = g_exec_frame;
        g_exec_frame = g_ready_frame;
        g_ready_frame = tmp;
        frame_reset(&g_ready_frame);
        new_frame = true;
    }
    pthread_mutex_unlock(&g_frame_lock);

    NvnTexture *tex = atomic_load(&g_present_tex);
    uint64_t req = atomic_load(&g_present_req_seq);
    g_wgpu.frames++;

    WGPUSurfaceTexture st = WGPU_SURFACE_TEXTURE_INIT;
    wgpuSurfaceGetCurrentTexture(g_wgpu.surface, &st);
    if (st.status == WGPUSurfaceGetCurrentTextureStatus_Outdated ||
        st.status == WGPUSurfaceGetCurrentTextureStatus_Lost) {
        if (st.texture) wgpuTextureRelease(st.texture);
        configure_surface(g_wgpu.width, g_wgpu.height);
        return;
    }
    if (st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
        st.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
        if (st.texture) wgpuTextureRelease(st.texture);
        return;
    }

    WGPUTextureView view = wgpuTextureCreateView(st.texture, NULL);
    uint32_t swap_w = wgpuTextureGetWidth(st.texture);
    uint32_t swap_h = wgpuTextureGetHeight(st.texture);
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g_wgpu.device, NULL);

    uint64_t t0 = plat_now_ns();
    uint32_t replayed = 0;
    bool should_replay = g_exec_frame.has_data && g_exec_frame.num_ops > 0 &&
                         (new_frame || req != g_last_replayed_seq);
    if (should_replay) {
        replayed = replay_frame(enc, &g_exec_frame, tex, view, swap_w, swap_h);
        g_last_replayed_seq = req;
    }
    uint64_t t1 = plat_now_ns();

    // Final blit pass to present_tex -> #canvas (or clear color if no present_tex rendered yet)
    double r = g_wgpu.last_clear[0];
    double g = g_wgpu.last_clear[1];
    double b = g_wgpu.last_clear[2];
    double a = g_wgpu.last_clear[3];
    if (!g_wgpu.has_clear) {
        double t = (double)g_wgpu.frames * 0.04;
        r = 0.06 + 0.04 * sin(t);
        g = 0.12 + 0.06 * sin(t + 1.0);
        b = 0.24 + 0.10 * sin(t + 2.0);
        a = 1.0;
    }

    WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    ca.view = view;
    ca.loadOp = WGPULoadOp_Clear;
    ca.storeOp = WGPUStoreOp_Store;
    ca.clearValue = (WGPUColor){r, g, b, a};
    WGPURenderPassDescriptor rpd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rpd.colorAttachmentCount = 1;
    rpd.colorAttachments = &ca;
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &rpd);
    if (tex) {
        WgpuTexture *wt = wgpu_tex_get(tex);
        if (wt && wt->view) {
            wgpu_blit_present(rp, wt->view);
        }
    }
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);

    WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
    wgpuCommandEncoderRelease(enc);

    // Flush ALL staged VB/IB/UBO/SSBO writes in at most 3 wgpuQueueWriteBuffer calls!
    wgpu_buffers_flush();
    uint64_t t2 = plat_now_ns();

    wgpuQueueSubmit(g_wgpu.queue, 1, &cb);
    wgpuCommandBufferRelease(cb);
    wgpuTextureViewRelease(view);
    wgpuTextureRelease(st.texture);
    wgpu_buffers_reset_frame();
    wgpu_tex_collect_deferred();
    uint64_t t3 = plat_now_ns();
    atomic_store(&g_present_done_seq, req);

    // Update keyboard/mouse button prompt glyph sheets in guest memory.
    { void prompts_frame(void); prompts_frame(); }

    // Push live FPS overlay to the browser HUD when [Performance] ShowFPS is enabled.
    static uint64_t fps_t0, fps_req0;
    static int fps_shown_last = -1;
    static double fps_ms_acc;
    static uint32_t fps_ms_cnt;
    if (should_replay) { fps_ms_acc += (double)(t3 - t0) / 1e6; fps_ms_cnt++; }
    if (!fps_t0) { fps_t0 = t3; fps_req0 = req; }
    bool show_fps = config_show_fps();
    if (!show_fps && fps_shown_last != 0) {
        fps_shown_last = 0;
        MAIN_THREAD_EM_ASM({ if (window.mhguSetFps) window.mhguSetFps(0, 0, 0); });
    } else if (show_fps && t3 - fps_t0 >= 250000000ull) {
        double dt = (double)(t3 - fps_t0) / 1e9;
        int gfps_x10 = (int)((double)(req - fps_req0) * 10.0 / dt + 0.5);
        int fms_x10 = fps_ms_cnt ? (int)(fps_ms_acc * 10.0 / (double)fps_ms_cnt + 0.5) : 0;
        fps_t0 = t3;
        fps_req0 = req;
        fps_ms_acc = 0;
        fps_ms_cnt = 0;
        fps_shown_last = 1;
        MAIN_THREAD_EM_ASM({
            if (window.mhguSetFps) window.mhguSetFps(1, $0, $1);
        }, gfps_x10, fms_x10);
    }

    static double acc_rep_ms, acc_flush_ms, acc_sub_ms;
    static uint32_t acc_frames;
    if (should_replay) {
        acc_rep_ms += (double)(t1 - t0) / 1e6;
        acc_flush_ms += (double)(t2 - t1) / 1e6;
        acc_sub_ms += (double)(t3 - t2) / 1e6;
        acc_frames++;
    }

    if (g_wgpu.frames == 1 || (g_wgpu.frames % 120) == 0) {
        double nf = acc_frames ? (double)acc_frames : 1.0;
        LOG("[webgpu] present #%llu (gp=%llu, ops=%u, rep=%u, arena=%.1fMB/%s, pipes=%u, tex=%llu, d2f=%u, ms[rep=%.1f flush=%.1f sub=%.1f], skip[nrt=%u gmem=%u fd=%u pipe=%u bg=%u vb=%u ib=%u])\n",
            (unsigned long long)g_wgpu.frames,
            (unsigned long long)req,
            g_exec_frame.num_ops,
            replayed,
            (double)g_exec_frame.arena_used / (1024.0 * 1024.0),
            g_exec_frame.arena_overflow ? "OVF" : "ok",
            wgpu_pipeline_count(),
            (unsigned long long)g_wgpu.textures_created,
            wgpu_d2f_call_count(),
            acc_rep_ms / nf, acc_flush_ms / nf, acc_sub_ms / nf,
            g_skip_nrt, g_skip_gmem, g_skip_fdepth, g_skip_pipe, g_skip_bg, g_skip_vb, g_skip_ib);
        acc_rep_ms = acc_flush_ms = acc_sub_ms = 0;
        acc_frames = 0;
        g_skip_nrt = g_skip_gmem = g_skip_fdepth = g_skip_pipe = g_skip_bg = g_skip_vb = g_skip_ib = 0;
    }
}

void backend_texture_destroyed(NvnTexture *tex) { wgpu_tex_destroy(tex); }
void backend_pool_written(uint64_t addr, uint64_t size) { (void)addr; (void)size; }
void backend_program_created(const NvnProgram *p) { wgpu_program_register(p); }
void backend_photo_requested(void) {}
void renderer_sync(void) {}
uint64_t renderer_fence_seq(void) { return g_wgpu.fence_seq; }
void renderer_wait_seq(uint64_t seq) { (void)seq; }
void renderer_flush(void) {}

#endif // !MHGU_NULL_BACKEND && __EMSCRIPTEN__
