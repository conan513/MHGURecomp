// Shared internal types and declarations for MHGURecomp's WebGPU backend.
#pragma once

#if !defined(MHGU_NULL_BACKEND) && defined(__EMSCRIPTEN__)

#include <stdbool.h>
#include <stdint.h>
#include <webgpu/webgpu.h>

#include "../nvn.h"
#include "../maxwell/shader.h"
#include "../tegra.h"

typedef struct WgpuTexture {
    WGPUTexture texture;
    WGPUTextureView view;
    WGPUTextureView depth_sample_view;
    WGPUTexture depth_float_tex;
    WGPUTextureView depth_float_view;
    bool depth_float_dirty;
    WGPUTexture snap_tex;
    WGPUTextureView snap_view;
    WGPUTextureFormat format;
    WGPUTextureViewDimension view_dim;
    uint32_t width, height, depth, layers, levels;
    uint32_t nvn_format;
    bool is_depth;
    bool is_uint;
    bool is_sint;
    bool needs_astc_decode;
    bool uploaded;
    bool is_rt;
    bool is_dynamic;
    uint64_t content_hash;
    uint64_t checked_frame;
} WgpuTexture;

typedef struct WgpuSampler {
    WGPUSampler sampler;
} WgpuSampler;

#define WGPU_MAX_TEX 16

typedef struct WgpuProgram {
    WGPUShaderModule vs;
    WGPUShaderModule fs;
    WGPUShaderModule cs;
    uint64_t vs_hash;
    uint64_t fs_hash;
    uint64_t cs_hash;
    uint32_t vs_attr_mask;
    uint32_t vs_out_mask;
    uint32_t fs_rt_mask;
    bool fs_writes_depth;
    bool fs_uses_discard;
    uint32_t stage_mask;
    // Binding reflection for explicit bind group layouts
    uint32_t cbuf_mask[2];        // 0=VS, 1=FS
    uint32_t cbuf_storage_mask[2];// cbufs promoted to read-only storage (when >12 UBOs/stage)
    uint32_t cbuf_nvec[2][18];    // vec4<u32> count declared in WGSL
    uint8_t  ntex[2];
    ShaderTexture tex[2][WGPU_MAX_TEX];
    bool uses_rscale[2];
    bool uses_tint[2];
    bool uses_alpha_ref[2];
    bool uses_gmem[2];
    bool uses_gmem_store[2];
    WGPUBindGroupLayout bgl[2];
    WGPUPipelineLayout pipe_layout;
    uint64_t attr_kind_key;       // 2 bits per vertex attrib (0=f32, 1=i32, 2=u32)
    uint8_t  alpha_func;          // NVN alpha test (0=off, 1..7)
    struct WgpuProgram *next;     // linked list of (attr_kind, alpha_func) variants
    bool translated;
} WgpuProgram;

typedef struct WgpuDrawState {
    const NvnProgram *program;
    NvnDescPool *tpool;
    NvnDescPool *spool;
    uint64_t rt_tex[8];
    uint64_t depth_tex;
    int rt_count;
    float viewport[4];   // x, y, w, h
    int32_t scissor[4];  // x, y, w, h
    float depth_range[2];
    float blend_color[4];
    float alpha_ref;
    uint8_t stencil_ref[2];
    bool render_enable;
    bool depth_clamp;
    // Vertex input state
    uint32_t attrib[16];
    int nattrib;
    uint32_t stream[16][2]; // [0]=stride, [1]=divisor
    int nstream;
    uint64_t vbuf_addr[16];
    uint64_t vbuf_size[16];
    // Uniform buffers: [stage][slot]
    uint64_t ubuf_addr[6][18];
    uint64_t ubuf_size[6][18];
    // Bound texture handles: [stage][slot] (low 20 bits = tex idx, high 12 bits = samp idx)
    uint64_t tex_handle[6][32];
    // Fixed-function state bytes
    uint8_t blend[8][8];
    uint8_t color_state[4];
    uint32_t channel_mask;
    uint8_t ds[8];
    uint8_t poly[4];
    float poly_offset[3];
} WgpuDrawState;

typedef struct WgpuState {
    WGPUInstance instance;
    WGPUAdapter adapter;
    WGPUDevice device;
    WGPUQueue queue;
    WGPUSurface surface;
    WGPUTextureFormat surface_format;
    uint32_t width;
    uint32_t height;
    bool ready;
    bool failed;

    // Built-in fullscreen blit pipeline for presenting an NvnTexture to #canvas
    WGPUShaderModule blit_shader;
    WGPUBindGroupLayout blit_bgl;
    WGPURenderPipeline blit_pipe;
    WGPUSampler blit_sampler;

    // Built-in depth->R32Float copy pipeline (lets float samplers read Depth24PlusStencil8)
    WGPUShaderModule d2f_shader;
    WGPUBindGroupLayout d2f_bgl;
    WGPURenderPipeline d2f_pipe;

    // Feature flags probed from adapter
    bool feat_bc;
    bool feat_astc;
    bool feat_float32_filterable;

    // Frame & command counters
    volatile uint64_t fence_seq;
    uint64_t frames;
    uint64_t cmd_lists;
    uint64_t draws;
    uint64_t dispatches;
    uint64_t clears;
    uint64_t copies;
    uint64_t textures_created;
    uint64_t programs_created;

    double last_clear[4];
    bool has_clear;
    WgpuDrawState ds;
} WgpuState;

extern WgpuState g_wgpu;

// wgpu_textures.c
WGPUTextureFormat wgpu_nvn_format(uint32_t nvn_fmt, bool *is_depth, bool *needs_decode);
WgpuTexture *wgpu_tex_get(NvnTexture *tex);
void wgpu_tex_upload(NvnTexture *tex, WgpuTexture *wt);
void wgpu_tex_sync(NvnTexture *tex, WgpuTexture *wt, uint64_t frame);
void wgpu_tex_destroy(NvnTexture *tex);
void wgpu_tex_collect_deferred(void);
WGPUSampler wgpu_sampler_get(const NvnSamplerDesc *s);
WGPUSampler wgpu_sampler_get_cmp(const NvnSamplerDesc *s);
void wgpu_sampler_destroy(NvnSamplerDesc *s);

// wgpu_shaders.c
void wgpu_shaders_init(void);
void wgpu_shaders_shutdown(void);
void wgpu_program_register(const NvnProgram *p);
void wgpu_program_ensure_translated(const NvnProgram *p);
uint64_t wgpu_attr_kind_key(const uint32_t attrib[16], int nattrib);
const WgpuProgram *wgpu_program_get_variant(const NvnProgram *p, uint64_t attr_kind_key, uint8_t alpha_func);
WGPUShaderModule wgpu_compile_wgsl(const char *label, const char *code);
void wgpu_blit_present(WGPURenderPassEncoder rp, WGPUTextureView src_view);
void wgpu_depth_to_float(WGPUCommandEncoder enc, WgpuTexture *dwt);

typedef struct WgpuBufferSlice {
    WGPUBuffer buffer;
    uint64_t offset;
    uint64_t size;
} WgpuBufferSlice;

// wgpu_wgsl.c
char *wgpu_glsl_to_wgsl(const ShaderInfo *info, int stage, const ShaderKey *key, WgpuProgram *out_prog);

// wgpu_buffers.c
void wgpu_buffers_init(void);
void wgpu_buffers_flush(void);
void wgpu_buffers_reset_frame(void);
void wgpu_buffers_shutdown(void);
WgpuBufferSlice wgpu_buf_upload(const void *data, uint64_t size, WGPUBufferUsage usage, uint64_t align);
WgpuBufferSlice wgpu_buf_upload_padded(const void *data, uint64_t copy_size, uint64_t total_size,
                                       WGPUBufferUsage usage, uint64_t align);

// wgpu_pipeline.c
void wgpu_pipeline_init(void);
void wgpu_pipeline_shutdown(void);
uint32_t wgpu_pipeline_count(void);
WGPUPrimitiveTopology wgpu_map_topology(uint32_t nvn_prim);
WGPUVertexFormat wgpu_map_vertex_format(uint32_t nvn_fmt);
WGPURenderPipeline wgpu_pipeline_lookup(const WgpuProgram *prog,
                                        uint32_t topology,
                                        WGPUIndexFormat strip_idx_fmt,
                                        const uint32_t attrib[16],
                                        int nattrib,
                                        const uint32_t stream[16][2],
                                        int nstream,
                                        const uint8_t color_state[4],
                                        const uint8_t blend[8][8],
                                        uint32_t channel_mask,
                                        const uint8_t ds[8],
                                        const uint8_t poly[4],
                                        const float poly_offset[3],
                                        WGPUTextureFormat rt_fmt,
                                        WGPUTextureFormat depth_fmt);

// webgpu_backend.c (called from ui_tick on the WebGPU-owning thread)
void wgpu_ui_present_tick(void);

#endif // !MHGU_NULL_BACKEND && __EMSCRIPTEN__
