// WebGPU render pipeline cache & state mapping for MHGURecomp's NVN backend.
#if !defined(MHGU_NULL_BACKEND) && defined(__EMSCRIPTEN__)

#include <stdlib.h>
#include <string.h>

#include "wgpu_internal.h"
#include "../../log.h"

#define MAX_CACHED_PIPES 1024

typedef struct PipeKey {
    uint64_t vs_hash;
    uint64_t fs_hash;
    uint64_t pipe_layout;
    uint32_t rt_format;
    uint32_t depth_format;
    uint32_t topology;
    uint32_t strip_idx_fmt;
    uint32_t attr_mask;
    uint32_t attr_hash;
    uint32_t blend_hash;
    uint32_t ds_poly_hash;
    uint32_t channel_mask;
} PipeKey;

typedef struct PipeEntry {
    PipeKey key;
    WGPURenderPipeline pipeline;
    bool valid;
} PipeEntry;

static PipeEntry g_pipes[MAX_CACHED_PIPES];
static uint32_t g_pipe_count;

void wgpu_pipeline_init(void) {
    memset(g_pipes, 0, sizeof(g_pipes));
    g_pipe_count = 0;
}

void wgpu_pipeline_shutdown(void) {
    for (uint32_t i = 0; i < MAX_CACHED_PIPES; i++) {
        if (g_pipes[i].valid && g_pipes[i].pipeline) {
            wgpuRenderPipelineRelease(g_pipes[i].pipeline);
        }
    }
    memset(g_pipes, 0, sizeof(g_pipes));
    g_pipe_count = 0;
}

uint32_t wgpu_pipeline_count(void) {
    return g_pipe_count;
}

static uint32_t fnv32(uint32_t h, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static uint32_t pipe_hash(const PipeKey *k) {
    return fnv32(2166136261u, k, sizeof(*k));
}

WGPUPrimitiveTopology wgpu_map_topology(uint32_t nvn_prim) {
    switch (nvn_prim) {
        case 0: return WGPUPrimitiveTopology_PointList;
        case 1: return WGPUPrimitiveTopology_LineList;
        case 3: return WGPUPrimitiveTopology_LineStrip;
        case 4: return WGPUPrimitiveTopology_TriangleList;
        case 5: return WGPUPrimitiveTopology_TriangleStrip;
        default: return WGPUPrimitiveTopology_TriangleList;
    }
}

WGPUVertexFormat wgpu_map_vertex_format(uint32_t f) {
    switch (f) {
        case 0x01: return WGPUVertexFormat_Unorm8;
        case 0x02: return WGPUVertexFormat_Snorm8;
        case 0x03: return WGPUVertexFormat_Uint8;
        case 0x04: return WGPUVertexFormat_Sint8;
        case 0x05: return WGPUVertexFormat_Float16;
        case 0x06: return WGPUVertexFormat_Unorm16;
        case 0x07: return WGPUVertexFormat_Snorm16;
        case 0x08: return WGPUVertexFormat_Uint16;
        case 0x09: return WGPUVertexFormat_Sint16;
        case 0x0A: return WGPUVertexFormat_Float32;
        case 0x0B: return WGPUVertexFormat_Uint32;
        case 0x0C: return WGPUVertexFormat_Sint32;
        case 0x0D: return WGPUVertexFormat_Unorm8x2;
        case 0x0E: return WGPUVertexFormat_Snorm8x2;
        case 0x0F: return WGPUVertexFormat_Uint8x2;
        case 0x10: return WGPUVertexFormat_Sint8x2;
        case 0x11: return WGPUVertexFormat_Float16x2;
        case 0x12: return WGPUVertexFormat_Unorm16x2;
        case 0x13: return WGPUVertexFormat_Snorm16x2;
        case 0x14: return WGPUVertexFormat_Uint16x2;
        case 0x15: return WGPUVertexFormat_Sint16x2;
        case 0x16: return WGPUVertexFormat_Float32x2;
        case 0x17: return WGPUVertexFormat_Uint32x2;
        case 0x18: return WGPUVertexFormat_Sint32x2;
        // 3-component 8/16-bit formats promoted to 4-component (WebGPU doesn't have 3-comp 8/16)
        case 0x19: return WGPUVertexFormat_Unorm8x4;
        case 0x1A: return WGPUVertexFormat_Snorm8x4;
        case 0x1B: return WGPUVertexFormat_Uint8x4;
        case 0x1C: return WGPUVertexFormat_Sint8x4;
        case 0x1D: return WGPUVertexFormat_Float16x4;
        case 0x1E: return WGPUVertexFormat_Unorm16x4;
        case 0x1F: return WGPUVertexFormat_Snorm16x4;
        case 0x20: return WGPUVertexFormat_Uint16x4;
        case 0x21: return WGPUVertexFormat_Sint16x4;
        case 0x22: return WGPUVertexFormat_Float32x3;
        case 0x23: return WGPUVertexFormat_Uint32x3;
        case 0x24: return WGPUVertexFormat_Sint32x3;
        case 0x25: return WGPUVertexFormat_Unorm8x4;
        case 0x26: return WGPUVertexFormat_Snorm8x4;
        case 0x27: return WGPUVertexFormat_Uint8x4;
        case 0x28: return WGPUVertexFormat_Sint8x4;
        case 0x29: return WGPUVertexFormat_Float16x4;
        case 0x2A: return WGPUVertexFormat_Unorm16x4;
        case 0x2B: return WGPUVertexFormat_Snorm16x4;
        case 0x2C: return WGPUVertexFormat_Uint16x4;
        case 0x2D: return WGPUVertexFormat_Sint16x4;
        case 0x2E: return WGPUVertexFormat_Float32x4;
        case 0x2F: return WGPUVertexFormat_Uint32x4;
        case 0x30: return WGPUVertexFormat_Sint32x4;
        case 0x3D: return WGPUVertexFormat_Unorm10_10_10_2;
        case 0x51: return WGPUVertexFormat_Uint8;
        case 0x69: return WGPUVertexFormat_Snorm8x4; // 4-byte placeholder for A2B10G10R10_SNORM
        default:   return WGPUVertexFormat_Float32x4;
    }
}

static WGPUBlendFactor map_blend_factor(uint8_t f) {
    switch (f) {
        case 1: return WGPUBlendFactor_Zero;
        case 2: return WGPUBlendFactor_One;
        case 3: return WGPUBlendFactor_Src;
        case 4: return WGPUBlendFactor_OneMinusSrc;
        case 5: return WGPUBlendFactor_SrcAlpha;
        case 6: return WGPUBlendFactor_OneMinusSrcAlpha;
        case 7: return WGPUBlendFactor_DstAlpha;
        case 8: return WGPUBlendFactor_OneMinusDstAlpha;
        case 9: return WGPUBlendFactor_Dst;
        case 10: return WGPUBlendFactor_OneMinusDst;
        case 11: return WGPUBlendFactor_SrcAlphaSaturated;
        case 0x61: return WGPUBlendFactor_Constant;
        case 0x62: return WGPUBlendFactor_OneMinusConstant;
        default: return WGPUBlendFactor_One;
    }
}

static WGPUBlendOperation map_blend_op(uint8_t op) {
    switch (op) {
        case 2: return WGPUBlendOperation_Subtract;
        case 3: return WGPUBlendOperation_ReverseSubtract;
        case 4: return WGPUBlendOperation_Min;
        case 5: return WGPUBlendOperation_Max;
        default: return WGPUBlendOperation_Add;
    }
}

static WGPUCompareFunction map_compare(uint8_t c) {
    switch (c) {
        case 1: return WGPUCompareFunction_Never;
        case 2: return WGPUCompareFunction_Less;
        case 3: return WGPUCompareFunction_Equal;
        case 4: return WGPUCompareFunction_LessEqual;
        case 5: return WGPUCompareFunction_Greater;
        case 6: return WGPUCompareFunction_NotEqual;
        case 7: return WGPUCompareFunction_GreaterEqual;
        default: return WGPUCompareFunction_Always;
    }
}

static uint32_t vertex_format_byte_size(WGPUVertexFormat fmt) {
    switch (fmt) {
        case WGPUVertexFormat_Unorm8:
        case WGPUVertexFormat_Snorm8:
        case WGPUVertexFormat_Uint8:
        case WGPUVertexFormat_Sint8:
            return 1;
        case WGPUVertexFormat_Unorm8x2:
        case WGPUVertexFormat_Snorm8x2:
        case WGPUVertexFormat_Uint8x2:
        case WGPUVertexFormat_Sint8x2:
        case WGPUVertexFormat_Float16:
        case WGPUVertexFormat_Unorm16:
        case WGPUVertexFormat_Snorm16:
        case WGPUVertexFormat_Uint16:
        case WGPUVertexFormat_Sint16:
            return 2;
        case WGPUVertexFormat_Unorm8x4:
        case WGPUVertexFormat_Snorm8x4:
        case WGPUVertexFormat_Uint8x4:
        case WGPUVertexFormat_Sint8x4:
        case WGPUVertexFormat_Float16x2:
        case WGPUVertexFormat_Unorm16x2:
        case WGPUVertexFormat_Snorm16x2:
        case WGPUVertexFormat_Uint16x2:
        case WGPUVertexFormat_Sint16x2:
        case WGPUVertexFormat_Float32:
        case WGPUVertexFormat_Uint32:
        case WGPUVertexFormat_Sint32:
        case WGPUVertexFormat_Unorm10_10_10_2:
            return 4;
        case WGPUVertexFormat_Float16x4:
        case WGPUVertexFormat_Unorm16x4:
        case WGPUVertexFormat_Snorm16x4:
        case WGPUVertexFormat_Uint16x4:
        case WGPUVertexFormat_Sint16x4:
        case WGPUVertexFormat_Float32x2:
        case WGPUVertexFormat_Uint32x2:
        case WGPUVertexFormat_Sint32x2:
            return 8;
        case WGPUVertexFormat_Float32x3:
        case WGPUVertexFormat_Uint32x3:
        case WGPUVertexFormat_Sint32x3:
            return 12;
        default:
            return 16;
    }
}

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
                                        WGPUTextureFormat depth_fmt) {
    if (!prog || !prog->vs || !prog->fs || !prog->pipe_layout || !g_wgpu.device) return NULL;

    bool has_bias = poly && ((poly[3] & 4) != 0) && poly_offset;
    float bias_vals[3] = {0.0f, 0.0f, 0.0f};
    if (has_bias) {
        bias_vals[0] = poly_offset[0];
        bias_vals[1] = poly_offset[1];
        bias_vals[2] = poly_offset[2];
    }

    uint32_t ah = 2166136261u;
    ah = fnv32(ah, attrib, (size_t)(nattrib > 16 ? 16 : nattrib) * 4);
    ah = fnv32(ah, stream, (size_t)(nstream > 16 ? 16 : nstream) * 8);
    uint32_t bh = 2166136261u;
    bh = fnv32(bh, color_state, 4);
    bh = fnv32(bh, blend, 64);
    uint32_t dph = 2166136261u;
    dph = fnv32(dph, ds, 8);
    dph = fnv32(dph, poly, 4);
    if (has_bias) dph = fnv32(dph, bias_vals, sizeof(bias_vals));

    PipeKey key;
    memset(&key, 0, sizeof(key));
    key.vs_hash = prog->vs_hash;
    key.fs_hash = prog->fs_hash;
    key.pipe_layout = (uint64_t)(uintptr_t)prog->pipe_layout;
    key.rt_format = (uint32_t)rt_fmt;
    key.depth_format = (uint32_t)depth_fmt;
    key.topology = topology;
    key.strip_idx_fmt = (uint32_t)strip_idx_fmt;
    key.attr_mask = prog->vs_attr_mask;
    key.attr_hash = ah;
    key.blend_hash = bh;
    key.ds_poly_hash = dph;
    key.channel_mask = channel_mask;

    uint32_t slot = pipe_hash(&key) & (MAX_CACHED_PIPES - 1);
    for (uint32_t i = 0; i < MAX_CACHED_PIPES; i++) {
        uint32_t idx = (slot + i) & (MAX_CACHED_PIPES - 1);
        if (!g_pipes[idx].valid) {
            slot = idx;
            break;
        }
        if (memcmp(&g_pipes[idx].key, &key, sizeof(key)) == 0) {
            return g_pipes[idx].pipeline;
        }
    }

    // Color targets & blending (rt_fmt == Undefined means depth-only pass: omit fragment stage).
    // Note: depth-only passes with alpha test / KIL pass a dummy RGBA8Unorm rt_fmt with channel_mask = 0
    // so WebGPU executes discard; before writing depth without touching any real color target.
    WGPUBlendState blend_states[8];
    WGPUColorTargetState color_targets[8];
    WGPUFragmentState fs = WGPU_FRAGMENT_STATE_INIT;
    bool depth_only = (rt_fmt == WGPUTextureFormat_Undefined);
    if (!depth_only) {
        uint32_t rt_count = 0;
        for (int rt = 0; rt < 8; rt++) {
            if (!((prog->fs_rt_mask >> (rt * 4)) & 0xF)) continue;
            color_targets[rt_count] = WGPU_COLOR_TARGET_STATE_INIT;
            color_targets[rt_count].format = rt_fmt;
            uint32_t cm = (channel_mask >> (rt * 4)) & 0xF;
            color_targets[rt_count].writeMask =
                ((cm & 1) ? WGPUColorWriteMask_Red : 0) |
                ((cm & 2) ? WGPUColorWriteMask_Green : 0) |
                ((cm & 4) ? WGPUColorWriteMask_Blue : 0) |
                ((cm & 8) ? WGPUColorWriteMask_Alpha : 0);
            if (color_state && ((color_state[0] >> rt) & 1) && blend) {
                const uint8_t *b = blend[rt];
                WGPUBlendOperation cop = map_blend_op(b[5]);
                WGPUBlendOperation aop = map_blend_op(b[6]);
                blend_states[rt_count].color.operation = cop;
                blend_states[rt_count].color.srcFactor = map_blend_factor(b[1]);
                blend_states[rt_count].color.dstFactor = map_blend_factor(b[2]);
                blend_states[rt_count].alpha.operation = aop;
                blend_states[rt_count].alpha.srcFactor = map_blend_factor(b[3]);
                blend_states[rt_count].alpha.dstFactor = map_blend_factor(b[4]);
                if (cop == WGPUBlendOperation_Min || cop == WGPUBlendOperation_Max) {
                    blend_states[rt_count].color.srcFactor = WGPUBlendFactor_One;
                    blend_states[rt_count].color.dstFactor = WGPUBlendFactor_One;
                }
                if (aop == WGPUBlendOperation_Min || aop == WGPUBlendOperation_Max) {
                    blend_states[rt_count].alpha.srcFactor = WGPUBlendFactor_One;
                    blend_states[rt_count].alpha.dstFactor = WGPUBlendFactor_One;
                }
                color_targets[rt_count].blend = &blend_states[rt_count];
            }
            rt_count++;
        }
        if (rt_count == 0) {
            color_targets[0] = WGPU_COLOR_TARGET_STATE_INIT;
            color_targets[0].format = rt_fmt;
            uint32_t cm0 = channel_mask & 0xF;
            color_targets[0].writeMask =
                ((cm0 & 1) ? WGPUColorWriteMask_Red : 0) |
                ((cm0 & 2) ? WGPUColorWriteMask_Green : 0) |
                ((cm0 & 4) ? WGPUColorWriteMask_Blue : 0) |
                ((cm0 & 8) ? WGPUColorWriteMask_Alpha : 0);
            rt_count = 1;
        }
        fs.module = prog->fs;
        fs.entryPoint = (WGPUStringView){.data = "fs_main", .length = 7};
        fs.targetCount = rt_count;
        fs.targets = color_targets;
    }

    // Group vertex attributes by NVN stream index
    WGPUVertexAttribute stream_attrs[16][16];
    uint32_t stream_attr_count[16] = {0};
    uint32_t stream_used = 0;

    for (uint32_t i = 0; i < 32; i++) {
        if (!(prog->vs_attr_mask & (1u << i))) continue;
        uint32_t a = (i < (uint32_t)nattrib) ? attrib[i] : 0;
        uint32_t fmt_nvn = a & 0xFF;
        uint32_t s = (a >> 8) & 0x1F;
        uint32_t off = a >> 13;
        if (!fmt_nvn || s >= 16) continue;
        uint32_t cnt = stream_attr_count[s];
        if (cnt >= 16) continue;
        WGPUVertexAttribute *va = &stream_attrs[s][cnt];
        *va = WGPU_VERTEX_ATTRIBUTE_INIT;
        va->format = wgpu_map_vertex_format(fmt_nvn);
        va->offset = off;
        va->shaderLocation = i;
        stream_attr_count[s] = cnt + 1;
        stream_used |= 1u << s;
    }

    WGPUVertexBufferLayout vbufs[16];
    uint32_t vbuf_count = 0;
    // WebGPU vertex buffer slots map densely 0..15; match exactly what webgpu_backend.c binds!
    for (uint32_t s = 0; s < 16; s++) {
        if (!(stream_used & (1u << s))) continue;
        uint32_t stride = (s < (uint32_t)nstream) ? stream[s][0] : 0;
        uint32_t divisor = (s < (uint32_t)nstream && stride) ? stream[s][1] : 0;
        if (stride == 0) {
            // Ensure minimum stride covers attributes when NVN uses constant/0-stride stream
            uint32_t max_end = 16;
            for (uint32_t ai = 0; ai < stream_attr_count[s]; ai++) {
                uint32_t end = (uint32_t)stream_attrs[s][ai].offset + vertex_format_byte_size(stream_attrs[s][ai].format);
                if (end > max_end) max_end = end;
            }
            stride = (max_end + 3u) & ~3u;
        }
        vbufs[vbuf_count] = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
        vbufs[vbuf_count].arrayStride = stride;
        vbufs[vbuf_count].stepMode = divisor ? WGPUVertexStepMode_Instance : WGPUVertexStepMode_Vertex;
        vbufs[vbuf_count].attributeCount = stream_attr_count[s];
        vbufs[vbuf_count].attributes = stream_attrs[s];
        vbuf_count++;
    }

    WGPURenderPipelineDescriptor rpd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    rpd.layout = prog->pipe_layout;
    rpd.vertex.module = prog->vs;
    rpd.vertex.entryPoint = (WGPUStringView){.data = "vs_main", .length = 7};
    rpd.vertex.bufferCount = vbuf_count;
    rpd.vertex.buffers = vbuf_count ? vbufs : NULL;
    WGPUPrimitiveTopology wtopo = wgpu_map_topology(topology);
    rpd.primitive.topology = wtopo;
    if ((wtopo == WGPUPrimitiveTopology_TriangleStrip || wtopo == WGPUPrimitiveTopology_LineStrip) &&
        strip_idx_fmt != WGPUIndexFormat_Undefined) {
        rpd.primitive.stripIndexFormat = strip_idx_fmt;
    }
    uint8_t cull = poly ? poly[0] : 0;
    rpd.primitive.cullMode = (cull == 1) ? WGPUCullMode_Front
                           : (cull == 2) ? WGPUCullMode_Back
                           : WGPUCullMode_None;
    rpd.primitive.frontFace = (poly && poly[1] == 1) ? WGPUFrontFace_CCW : WGPUFrontFace_CW;
    rpd.multisample.count = 1;
    rpd.multisample.mask = 0xFFFFFFFFu;
    rpd.fragment = depth_only ? NULL : &fs;

    if (depth_fmt == WGPUTextureFormat_Undefined && !depth_only && prog->fs_writes_depth) {
        // WebGPU forbids frag_depth output when no depth/stencil attachment is present.
        return NULL;
    }
    if (depth_only && depth_fmt == WGPUTextureFormat_Undefined) return NULL;

    WGPUDepthStencilState dss = WGPU_DEPTH_STENCIL_STATE_INIT;
    if (depth_fmt != WGPUTextureFormat_Undefined) {
        dss.format = depth_fmt;
        bool dtest = ds && ds[0];
        dss.depthWriteEnabled = (dtest && ds[1]) ? WGPUOptionalBool_True : (prog->fs_writes_depth ? WGPUOptionalBool_True : WGPUOptionalBool_False);
        dss.depthCompare = dtest ? map_compare(ds[2]) : WGPUCompareFunction_Always;
        if (has_bias) {
            dss.depthBias = (int32_t)bias_vals[1];
            dss.depthBiasSlopeScale = bias_vals[0];
            dss.depthBiasClamp = bias_vals[2];
        }
        rpd.depthStencil = &dss;
    }

    WGPURenderPipeline pipe = wgpuDeviceCreateRenderPipeline(g_wgpu.device, &rpd);
    g_pipes[slot].key = key;
    g_pipes[slot].pipeline = pipe;
    g_pipes[slot].valid = true;
    if (pipe) g_pipe_count++;
    return pipe;
}

#endif // !MHGU_NULL_BACKEND && __EMSCRIPTEN__
