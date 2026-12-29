// WebGPU shader compilation, program registry, and built-in fullscreen blit pipeline.
#if !defined(MHGU_NULL_BACKEND) && defined(__EMSCRIPTEN__)

#include <stdlib.h>
#include <string.h>

#include "wgpu_internal.h"
#include "../../log.h"

extern uint32_t nvn_window_origin(void);
extern uint32_t nvn_depth_mode(void);

// Fullscreen triangle blit shader in WGSL (no vertex buffer required).
static const char k_blit_wgsl[] =
    "@group(0) @binding(0) var src_tex: texture_2d<f32>;\n"
    "@group(0) @binding(1) var src_samp: sampler;\n"
    "struct VsOut {\n"
    "  @builtin(position) pos: vec4<f32>,\n"
    "  @location(0) uv: vec2<f32>,\n"
    "};\n"
    "@vertex fn vs_main(@builtin(vertex_index) vid: u32) -> VsOut {\n"
    "  var p = array<vec2<f32>, 3>(\n"
    "    vec2<f32>(-1.0, -1.0),\n"
    "    vec2<f32>( 3.0, -1.0),\n"
    "    vec2<f32>(-1.0,  3.0)\n"
    "  );\n"
    "  var uv = array<vec2<f32>, 3>(\n"
    "    vec2<f32>(0.0, 1.0),\n"
    "    vec2<f32>(2.0, 1.0),\n"
    "    vec2<f32>(0.0, -1.0)\n"
    "  );\n"
    "  var out: VsOut;\n"
    "  out.pos = vec4<f32>(p[vid], 0.0, 1.0);\n"
    "  out.uv = uv[vid];\n"
    "  return out;\n"
    "}\n"
    "@fragment fn fs_main(in: VsOut) -> @location(0) vec4<f32> {\n"
    "  return textureSample(src_tex, src_samp, in.uv);\n"
    "}\n";

static uint64_t fnv1a_64(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

static void on_shader_compile_info(WGPUCompilationInfoRequestStatus status,
                                   WGPUCompilationInfo const *info,
                                   void *userdata1, void *userdata2) {
    (void)userdata2;
    char *code_copy = (char *)userdata1;
    bool had_err = false;
    if (status == WGPUCompilationInfoRequestStatus_Success && info) {
        static int err_dumps;
        for (size_t i = 0; i < info->messageCount; i++) {
            const WGPUCompilationMessage *m = &info->messages[i];
            if (m->type == WGPUCompilationMessageType_Error) {
                had_err = true;
                if (err_dumps < 12) {
                    LOG("[webgpu] WGSL error (line %llu:%llu): %.*s\n",
                        (unsigned long long)m->lineNum,
                        (unsigned long long)m->linePos,
                        (int)m->message.length,
                        m->message.data ? m->message.data : "");
                }
            }
        }
        if (had_err && code_copy && err_dumps < 3) {
            err_dumps++;
            LOG("[webgpu] --- FAILING WGSL #%d (len=%zu) ---\n%.3500s\n[webgpu] --- END WGSL ---\n",
                err_dumps, strlen(code_copy), code_copy);
        } else if (had_err) {
            err_dumps++;
        }
    }
    free(code_copy);
}

WGPUShaderModule wgpu_compile_wgsl(const char *label, const char *code) {
    if (!g_wgpu.device || !code) return NULL;
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = (WGPUStringView){.data = code, .length = strlen(code)};
    WGPUShaderModuleDescriptor smd = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    smd.nextInChain = &wgsl.chain;
    smd.label = (WGPUStringView){.data = label, .length = label ? strlen(label) : 0};
    WGPUShaderModule mod = wgpuDeviceCreateShaderModule(g_wgpu.device, &smd);
    if (mod) {
        WGPUCompilationInfoCallbackInfo cb = WGPU_COMPILATION_INFO_CALLBACK_INFO_INIT;
        cb.mode = WGPUCallbackMode_AllowSpontaneous;
        cb.callback = on_shader_compile_info;
        cb.userdata1 = strdup(code);
        wgpuShaderModuleGetCompilationInfo(mod, cb);
    }
    return mod;
}

void wgpu_shaders_init(void) {
    if (!g_wgpu.device || g_wgpu.blit_pipe) return;

    g_wgpu.blit_shader = wgpu_compile_wgsl("mhgu_blit", k_blit_wgsl);

    WGPUBindGroupLayoutEntry entries[2];
    memset(entries, 0, sizeof(entries));
    entries[0].binding = 0;
    entries[0].visibility = WGPUShaderStage_Fragment;
    entries[0].texture.sampleType = WGPUTextureSampleType_Float;
    entries[0].texture.viewDimension = WGPUTextureViewDimension_2D;
    entries[1].binding = 1;
    entries[1].visibility = WGPUShaderStage_Fragment;
    entries[1].sampler.type = WGPUSamplerBindingType_Filtering;

    WGPUBindGroupLayoutDescriptor bgld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    bgld.entryCount = 2;
    bgld.entries = entries;
    g_wgpu.blit_bgl = wgpuDeviceCreateBindGroupLayout(g_wgpu.device, &bgld);

    WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    pld.bindGroupLayoutCount = 1;
    pld.bindGroupLayouts = &g_wgpu.blit_bgl;
    WGPUPipelineLayout layout = wgpuDeviceCreatePipelineLayout(g_wgpu.device, &pld);

    WGPUColorTargetState color_target = WGPU_COLOR_TARGET_STATE_INIT;
    color_target.format = g_wgpu.surface_format;
    color_target.writeMask = WGPUColorWriteMask_All;

    WGPUFragmentState fs = WGPU_FRAGMENT_STATE_INIT;
    fs.module = g_wgpu.blit_shader;
    fs.entryPoint = (WGPUStringView){.data = "fs_main", .length = 7};
    fs.targetCount = 1;
    fs.targets = &color_target;

    WGPURenderPipelineDescriptor rpd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    rpd.label = (WGPUStringView){.data = "mhgu_blit_pipe", .length = 14};
    rpd.layout = layout;
    rpd.vertex.module = g_wgpu.blit_shader;
    rpd.vertex.entryPoint = (WGPUStringView){.data = "vs_main", .length = 7};
    rpd.primitive.topology = WGPUPrimitiveTopology_TriangleList;
    rpd.multisample.count = 1;
    rpd.multisample.mask = 0xFFFFFFFFu;
    rpd.fragment = &fs;

    g_wgpu.blit_pipe = wgpuDeviceCreateRenderPipeline(g_wgpu.device, &rpd);
    wgpuPipelineLayoutRelease(layout);

    WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
    sd.minFilter = WGPUFilterMode_Linear;
    sd.magFilter = WGPUFilterMode_Linear;
    sd.addressModeU = WGPUAddressMode_ClampToEdge;
    sd.addressModeV = WGPUAddressMode_ClampToEdge;
    g_wgpu.blit_sampler = wgpuDeviceCreateSampler(g_wgpu.device, &sd);

    LOG("[webgpu] blit WGSL pipeline ready\n");
}

void wgpu_shaders_shutdown(void) {
    if (g_wgpu.blit_sampler) { wgpuSamplerRelease(g_wgpu.blit_sampler); g_wgpu.blit_sampler = NULL; }
    if (g_wgpu.blit_pipe) { wgpuRenderPipelineRelease(g_wgpu.blit_pipe); g_wgpu.blit_pipe = NULL; }
    if (g_wgpu.blit_bgl) { wgpuBindGroupLayoutRelease(g_wgpu.blit_bgl); g_wgpu.blit_bgl = NULL; }
    if (g_wgpu.blit_shader) { wgpuShaderModuleRelease(g_wgpu.blit_shader); g_wgpu.blit_shader = NULL; }
}

void wgpu_program_register(const NvnProgram *p) {
    if (!p) return;
    g_wgpu.programs_created++;

    if (p->backend) return;
    WgpuProgram *wp = (WgpuProgram *)calloc(1, sizeof(*wp));
    if (!wp) return;
    wp->stage_mask = p->stage_mask;

    for (int i = 0; i < 6; i++) {
        if (!(p->stage_mask & (1u << i)) || !p->stages[i].code_addr) continue;
        const uint8_t *code = (const uint8_t *)G2H((uint32_t)p->stages[i].code_addr);
        uint64_t h = fnv1a_64(code, 256);
        if (i == STAGE_VERTEX) wp->vs_hash = h;
        else if (i == STAGE_FRAGMENT) wp->fs_hash = h;
        else if (i == STAGE_COMPUTE) wp->cs_hash = h;
    }

    ((NvnProgram *)p)->backend = wp;
}

static WGPUTextureViewDimension wgsl_view_dim(uint8_t t) {
    switch (t) {
        case TEXTYPE_1D:         return WGPUTextureViewDimension_1D;
        case TEXTYPE_3D:         return WGPUTextureViewDimension_3D;
        case TEXTYPE_CUBE:       return WGPUTextureViewDimension_Cube;
        case TEXTYPE_2D_ARRAY:   return WGPUTextureViewDimension_2DArray;
        case TEXTYPE_CUBE_ARRAY: return WGPUTextureViewDimension_CubeArray;
        default:                 return WGPUTextureViewDimension_2D;
    }
}

static WGPUBindGroupLayout build_stage_bgl(const WgpuProgram *wp, int stage_idx) {
    WGPUShaderStage vis = (stage_idx == 1) ? WGPUShaderStage_Fragment : WGPUShaderStage_Vertex;
    WGPUBindGroupLayoutEntry entries[64];
    size_t n = 0;

    for (int i = 0; i < 18 && n < 64; i++) {
        if (!(wp->cbuf_mask[stage_idx] & (1u << i))) continue;
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = (uint32_t)i;
        entries[n].visibility = vis;
        entries[n].buffer.type = WGPUBufferBindingType_Uniform;
        entries[n].buffer.minBindingSize = 0;
        n++;
    }
    if (wp->uses_gmem[stage_idx] && n < 64) {
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = GMEM_BUFFER_INDEX;
        entries[n].visibility = vis;
        entries[n].buffer.type = wp->uses_gmem_store[stage_idx] ? WGPUBufferBindingType_Storage : WGPUBufferBindingType_ReadOnlyStorage;
        n++;
    }
    if (wp->uses_rscale[stage_idx] && n < 64) {
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = 18;
        entries[n].visibility = vis;
        entries[n].buffer.type = WGPUBufferBindingType_Uniform;
        n++;
    }
    if (wp->uses_tint[stage_idx] && n < 64) {
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = 19;
        entries[n].visibility = vis;
        entries[n].buffer.type = WGPUBufferBindingType_Uniform;
        n++;
    }
    if (wp->uses_alpha_ref[stage_idx] && n < 64) {
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = ALPHA_REF_BUFFER_INDEX;
        entries[n].visibility = vis;
        entries[n].buffer.type = WGPUBufferBindingType_Uniform;
        n++;
    }
    for (int i = 0; i < wp->ntex[stage_idx] && n + 1 < 64; i++) {
        const ShaderTexture *t = &wp->tex[stage_idx][i];
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = (uint32_t)(32 + i);
        entries[n].visibility = vis;
        entries[n].texture.sampleType = t->shadow ? WGPUTextureSampleType_Depth : WGPUTextureSampleType_Float;
        entries[n].texture.viewDimension = wgsl_view_dim(t->type);
        n++;

        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = (uint32_t)(96 + i);
        entries[n].visibility = vis;
        entries[n].sampler.type = t->shadow ? WGPUSamplerBindingType_Comparison : WGPUSamplerBindingType_Filtering;
        n++;
    }

    WGPUBindGroupLayoutDescriptor bgld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    bgld.entryCount = n;
    bgld.entries = n ? entries : NULL;
    return wgpuDeviceCreateBindGroupLayout(g_wgpu.device, &bgld);
}

void wgpu_program_ensure_translated(const NvnProgram *p) {
    if (!p || !g_wgpu.ready) return;
    if (!p->backend) wgpu_program_register(p);
    WgpuProgram *wp = (WgpuProgram *)p->backend;
    if (!wp || wp->translated) return;
    wp->translated = true;

    static int trans_logs;
    bool log_it = (trans_logs < 8);
    if (log_it) trans_logs++;

    // Translate VS before FS so FS receives exact vs_out_mask (required by WebGPU interface matching).
    const int order[6] = {STAGE_VERTEX, STAGE_FRAGMENT, STAGE_GEOMETRY, STAGE_TESS_CTRL, STAGE_TESS_EVAL, STAGE_COMPUTE};
    for (int oi = 0; oi < 6; oi++) {
        int i = order[oi];
        if (!(p->stage_mask & (1u << i)) || !p->stages[i].code_addr) continue;
        const uint8_t *code = (const uint8_t *)G2H((uint32_t)p->stages[i].code_addr);
        ShaderKey key;
        memset(&key, 0, sizeof(key));
        key.glsl = 1;
        key.flip_y = (nvn_window_origin() == 0);
        key.depth_minus_one = (nvn_depth_mode() == 0);
        if (i == STAGE_FRAGMENT) key.vs_out_mask = wp->vs_out_mask;
        maxwell_no_int64 = true; // WGSL has no native 64-bit integers; emit pure 32-bit math
        ShaderInfo *si = maxwell_translate(code, 65536, i, &key);
        if (!si) continue;

        char *wgsl = wgpu_glsl_to_wgsl(si, i, &key, wp);
        if (log_it) {
            LOG("[webgpu] translate stage=%d insts=%u cbufs=%x ntex=%d attr=%x out=%x wgsl=%s (len=%zu)\n",
                i, si->num_insts, si->cbuf_mask, si->ntex, si->attr_mask, si->out_mask,
                wgsl ? "ok" : (si->error[0] ? si->error : "fail"), wgsl ? strlen(wgsl) : 0);
        }
        if (i == STAGE_VERTEX) {
            wp->vs_attr_mask = si->attr_mask;
            wp->vs_out_mask = si->out_mask;
        } else if (i == STAGE_FRAGMENT) {
            wp->fs_rt_mask = si->out_mask;
            wp->fs_writes_depth = si->writes_depth;
        }
        if (wgsl) {
            WGPUShaderModule mod = wgpu_compile_wgsl(i == STAGE_VERTEX ? "mhgu_vs" : (i == STAGE_FRAGMENT ? "mhgu_fs" : "mhgu_cs"), wgsl);
            if (i == STAGE_VERTEX) wp->vs = mod;
            else if (i == STAGE_FRAGMENT) wp->fs = mod;
            else if (i == STAGE_COMPUTE) wp->cs = mod;
            free(wgsl);
        }
        maxwell_free(si);
    }

    if (wp->vs && wp->fs && g_wgpu.device) {
        wp->bgl[0] = build_stage_bgl(wp, 0);
        wp->bgl[1] = build_stage_bgl(wp, 1);
        WGPUBindGroupLayout bgls[2] = {wp->bgl[0], wp->bgl[1]};
        WGPUPipelineLayoutDescriptor pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
        pld.bindGroupLayoutCount = 2;
        pld.bindGroupLayouts = bgls;
        wp->pipe_layout = wgpuDeviceCreatePipelineLayout(g_wgpu.device, &pld);
    }
}

void wgpu_blit_present(WGPURenderPassEncoder rp, WGPUTextureView src_view) {
    if (!rp || !src_view || !g_wgpu.blit_pipe || !g_wgpu.blit_bgl || !g_wgpu.blit_sampler) return;

    WGPUBindGroupEntry bge[2];
    memset(bge, 0, sizeof(bge));
    bge[0].binding = 0;
    bge[0].textureView = src_view;
    bge[1].binding = 1;
    bge[1].sampler = g_wgpu.blit_sampler;

    WGPUBindGroupDescriptor bgd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgd.layout = g_wgpu.blit_bgl;
    bgd.entryCount = 2;
    bgd.entries = bge;
    WGPUBindGroup bg = wgpuDeviceCreateBindGroup(g_wgpu.device, &bgd);
    if (!bg) return;

    wgpuRenderPassEncoderSetPipeline(rp, g_wgpu.blit_pipe);
    wgpuRenderPassEncoderSetBindGroup(rp, 0, bg, 0, NULL);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    wgpuBindGroupRelease(bg);
}

#endif // !MHGU_NULL_BACKEND && __EMSCRIPTEN__
