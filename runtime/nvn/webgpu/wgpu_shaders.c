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

// Depth -> R32Float copy shader so Depth24PlusStencil8 / Depth32Float can be sampled as texture_2d<f32>.
static const char k_d2f_wgsl[] =
    "@group(0) @binding(0) var src_depth: texture_depth_2d;\n"
    "@vertex fn vs_main(@builtin(vertex_index) vid: u32) -> @builtin(position) vec4<f32> {\n"
    "  var p = array<vec2<f32>, 3>(\n"
    "    vec2<f32>(-1.0, -1.0),\n"
    "    vec2<f32>( 3.0, -1.0),\n"
    "    vec2<f32>(-1.0,  3.0)\n"
    "  );\n"
    "  return vec4<f32>(p[vid], 0.0, 1.0);\n"
    "}\n"
    "@fragment fn fs_main(@builtin(position) pos: vec4<f32>) -> @location(0) vec4<f32> {\n"
    "  let d = textureLoad(src_depth, vec2<i32>(i32(pos.x), i32(pos.y)), 0);\n"
    "  return vec4<f32>(d, d, d, 1.0);\n"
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

    // Depth -> R32Float copy pipeline
    g_wgpu.d2f_shader = wgpu_compile_wgsl("mhgu_d2f", k_d2f_wgsl);
    WGPUBindGroupLayoutEntry d2f_entry;
    memset(&d2f_entry, 0, sizeof(d2f_entry));
    d2f_entry.binding = 0;
    d2f_entry.visibility = WGPUShaderStage_Fragment;
    d2f_entry.texture.sampleType = WGPUTextureSampleType_Depth;
    d2f_entry.texture.viewDimension = WGPUTextureViewDimension_2D;

    WGPUBindGroupLayoutDescriptor d2f_bgld = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
    d2f_bgld.entryCount = 1;
    d2f_bgld.entries = &d2f_entry;
    g_wgpu.d2f_bgl = wgpuDeviceCreateBindGroupLayout(g_wgpu.device, &d2f_bgld);

    WGPUPipelineLayoutDescriptor d2f_pld = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
    d2f_pld.bindGroupLayoutCount = 1;
    d2f_pld.bindGroupLayouts = &g_wgpu.d2f_bgl;
    WGPUPipelineLayout d2f_layout = wgpuDeviceCreatePipelineLayout(g_wgpu.device, &d2f_pld);

    WGPUColorTargetState d2f_ct = WGPU_COLOR_TARGET_STATE_INIT;
    d2f_ct.format = WGPUTextureFormat_R32Float;
    d2f_ct.writeMask = WGPUColorWriteMask_Red;

    WGPUFragmentState d2f_fs = WGPU_FRAGMENT_STATE_INIT;
    d2f_fs.module = g_wgpu.d2f_shader;
    d2f_fs.entryPoint = (WGPUStringView){.data = "fs_main", .length = 7};
    d2f_fs.targetCount = 1;
    d2f_fs.targets = &d2f_ct;

    WGPURenderPipelineDescriptor d2f_rpd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    d2f_rpd.label = (WGPUStringView){.data = "mhgu_d2f_pipe", .length = 13};
    d2f_rpd.layout = d2f_layout;
    d2f_rpd.vertex.module = g_wgpu.d2f_shader;
    d2f_rpd.vertex.entryPoint = (WGPUStringView){.data = "vs_main", .length = 7};
    d2f_rpd.primitive.topology = WGPUPrimitiveTopology_TriangleList;
    d2f_rpd.multisample.count = 1;
    d2f_rpd.multisample.mask = 0xFFFFFFFFu;
    d2f_rpd.fragment = &d2f_fs;

    g_wgpu.d2f_pipe = wgpuDeviceCreateRenderPipeline(g_wgpu.device, &d2f_rpd);
    wgpuPipelineLayoutRelease(d2f_layout);
}

static uint32_t g_d2f_calls;
uint32_t wgpu_d2f_call_count(void) { return g_d2f_calls; }

void wgpu_depth_to_float(WGPUCommandEncoder enc, WgpuTexture *dwt) {
    if (!enc || !dwt || !dwt->is_depth || !dwt->depth_sample_view || !g_wgpu.d2f_pipe || !g_wgpu.d2f_bgl) return;
    g_d2f_calls++;
    if (!dwt->depth_float_tex) {
        WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
        td.size = (WGPUExtent3D){dwt->width, dwt->height, 1};
        td.mipLevelCount = 1;
        td.sampleCount = 1;
        td.dimension = WGPUTextureDimension_2D;
        td.format = WGPUTextureFormat_R32Float;
        td.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_RenderAttachment;
        dwt->depth_float_tex = wgpuDeviceCreateTexture(g_wgpu.device, &td);
        if (dwt->depth_float_tex) dwt->depth_float_view = wgpuTextureCreateView(dwt->depth_float_tex, NULL);
    }
    if (!dwt->depth_float_view) return;

    WGPUBindGroupEntry bge;
    memset(&bge, 0, sizeof(bge));
    bge.binding = 0;
    bge.textureView = dwt->depth_sample_view;
    WGPUBindGroupDescriptor bgd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    bgd.layout = g_wgpu.d2f_bgl;
    bgd.entryCount = 1;
    bgd.entries = &bge;
    WGPUBindGroup bg = wgpuDeviceCreateBindGroup(g_wgpu.device, &bgd);
    if (!bg) return;

    WGPURenderPassColorAttachment ca = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    ca.view = dwt->depth_float_view;
    ca.loadOp = WGPULoadOp_Clear;
    ca.storeOp = WGPUStoreOp_Store;
    ca.clearValue = (WGPUColor){1.0, 1.0, 1.0, 1.0};
    WGPURenderPassDescriptor rpd = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rpd.colorAttachmentCount = 1;
    rpd.colorAttachments = &ca;
    WGPURenderPassEncoder rp = wgpuCommandEncoderBeginRenderPass(enc, &rpd);
    wgpuRenderPassEncoderSetPipeline(rp, g_wgpu.d2f_pipe);
    wgpuRenderPassEncoderSetBindGroup(rp, 0, bg, 0, NULL);
    wgpuRenderPassEncoderDraw(rp, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(rp);
    wgpuRenderPassEncoderRelease(rp);
    wgpuBindGroupRelease(bg);
    dwt->depth_float_dirty = false;
}

void wgpu_shaders_shutdown(void) {
    if (g_wgpu.d2f_pipe) { wgpuRenderPipelineRelease(g_wgpu.d2f_pipe); g_wgpu.d2f_pipe = NULL; }
    if (g_wgpu.d2f_bgl) { wgpuBindGroupLayoutRelease(g_wgpu.d2f_bgl); g_wgpu.d2f_bgl = NULL; }
    if (g_wgpu.d2f_shader) { wgpuShaderModuleRelease(g_wgpu.d2f_shader); g_wgpu.d2f_shader = NULL; }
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
        entries[n].buffer.type = (wp->cbuf_storage_mask[stage_idx] & (1u << i))
            ? WGPUBufferBindingType_ReadOnlyStorage
            : WGPUBufferBindingType_Uniform;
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
        entries[n].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        n++;
    }
    if (wp->uses_tint[stage_idx] && n < 64) {
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = 19;
        entries[n].visibility = vis;
        entries[n].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
        n++;
    }
    if (wp->uses_alpha_ref[stage_idx] && n < 64) {
        memset(&entries[n], 0, sizeof(entries[n]));
        entries[n].binding = ALPHA_REF_BUFFER_INDEX;
        entries[n].visibility = vis;
        entries[n].buffer.type = WGPUBufferBindingType_ReadOnlyStorage;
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

static int nvn_attr_kind(uint32_t fmt) {
    switch (fmt) {
        case 0x03: case 0x08: case 0x0B: case 0x0F: case 0x14: case 0x17: case 0x1B:
        case 0x20: case 0x23: case 0x27: case 0x2C: case 0x2F: case 0x3E:
            return 2; // unsigned int
        case 0x04: case 0x09: case 0x0C: case 0x10: case 0x15: case 0x18: case 0x1C:
        case 0x21: case 0x24: case 0x28: case 0x2D: case 0x30:
            return 1; // signed int
        default:
            return 0; // float
    }
}

uint64_t wgpu_attr_kind_key(const uint32_t attrib[16], int nattrib) {
    uint64_t k = 0;
    int n = nattrib < 16 ? nattrib : 16;
    for (int i = 0; i < n; i++) {
        uint64_t kind = (uint64_t)(nvn_attr_kind(attrib[i] & 0xFF) & 3);
        k |= kind << (i * 2);
    }
    return k;
}

void wgpu_dump_fs_alpha_wgsl(const NvnProgram *p, uint64_t attr_kind_key, uint8_t alpha_func, const char *tag) {
    if (!p || !(p->stage_mask & (1u << STAGE_FRAGMENT)) || !p->stages[STAGE_FRAGMENT].code_addr) return;
    const WgpuProgram *wp = (const WgpuProgram *)p->backend;
    const uint8_t *code = (const uint8_t *)G2H((uint32_t)p->stages[STAGE_FRAGMENT].code_addr);
    ShaderKey key;
    memset(&key, 0, sizeof(key));
    key.glsl = 1;
    key.flip_y = (nvn_window_origin() == 0);
    key.depth_minus_one = (nvn_depth_mode() == 0);
    key.vs_out_mask = wp ? wp->vs_out_mask : 0;
    key.alpha_func = (alpha_func >= 1 && alpha_func <= 7) ? alpha_func : 0;
    maxwell_no_int64 = true;
    ShaderInfo *si = maxwell_translate(code, 65536, STAGE_FRAGMENT, &key);
    if (!si) return;
    WgpuProgram dummy_wp;
    memset(&dummy_wp, 0, sizeof(dummy_wp));
    char *wgsl = wgpu_glsl_to_wgsl(si, STAGE_FRAGMENT, &key, &dummy_wp);
    if (wgsl) {
        size_t len = strlen(wgsl);
        LOG("[diag-af] %s af=%u uses_disc=%d uses_aref=%d len=%zu\n",
            tag, alpha_func, (int)si->uses_discard, (int)dummy_wp.uses_alpha_ref[1], len);
        // Log every line referencing textureSample or r5 = or alpha_ref
        const char *p = wgsl;
        int nlines = 0;
        while (*p && nlines < 60) {
            const char *nl = strchr(p, '\n');
            size_t ll = nl ? (size_t)(nl - p) : strlen(p);
            if (ll > 0 && ll < 300) {
                char buf[304];
                memcpy(buf, p, ll);
                buf[ll] = '\0';
                if (strstr(buf, "textureSample") || strstr(buf, "r5 =") || strstr(buf, "alpha_ref") || strstr(buf, "discard") || strstr(buf, "t[3]") || strstr(buf, "cb5[1]")) {
                    LOG("[diag-af]   %s\n", buf);
                    nlines++;
                }
            }
            if (!nl) break;
            p = nl + 1;
        }
        free(wgsl);
    }
    maxwell_free(si);
}

void wgpu_dump_program_wgsl(const NvnProgram *p, uint64_t attr_kind_key, const char *tag) {
    if (!p) return;
    const int order[2] = {STAGE_VERTEX, STAGE_FRAGMENT};
    for (int oi = 0; oi < 2; oi++) {
        int i = order[oi];
        if (!(p->stage_mask & (1u << i)) || !p->stages[i].code_addr) continue;
        const uint8_t *code = (const uint8_t *)G2H((uint32_t)p->stages[i].code_addr);
        ShaderKey key;
        memset(&key, 0, sizeof(key));
        key.glsl = 1;
        key.flip_y = (nvn_window_origin() == 0);
        key.depth_minus_one = (nvn_depth_mode() == 0);
        uint32_t vs_out = 0;
        if (i == STAGE_VERTEX) {
            for (int a = 0; a < 32; a++) key.attr_kind[a] = (uint8_t)((attr_kind_key >> (a * 2)) & 3u);
        } else {
            const WgpuProgram *wp = (const WgpuProgram *)p->backend;
            vs_out = wp ? wp->vs_out_mask : 0;
            key.vs_out_mask = vs_out;
        }
        maxwell_no_int64 = true;
        ShaderInfo *si = maxwell_translate(code, 65536, i, &key);
        if (!si) continue;
        WgpuProgram dummy_wp;
        memset(&dummy_wp, 0, sizeof(dummy_wp));
        char *wgsl = wgpu_glsl_to_wgsl(si, i, &key, &dummy_wp);
        if (wgsl) {
            size_t len = strlen(wgsl);
            LOG("[diag-wgsl] %s stage=%d len=%zu insts=%u cbufs=%x dyn=%x ntex=%d attr=%x out=%x\n",
                tag, i, len, si->num_insts, si->cbuf_mask, si->cbuf_dynamic, si->ntex, si->attr_mask, si->out_mask);
            // Print last ~2400 chars (where out.pos / out.c0 / return live)
            size_t start = len > 2400 ? len - 2400 : 0;
            LOG("[diag-wgsl] %s s%d tail +%zu/%zu: %s\n", tag, i, start, len, wgsl + start);
            free(wgsl);
        }
        maxwell_free(si);
    }
}

static void translate_program_variant(const NvnProgram *p, WgpuProgram *wp, uint64_t attr_kind_key, uint8_t alpha_func) {
    if (!p || !wp || wp->translated) return;
    wp->attr_kind_key = attr_kind_key;
    wp->alpha_func = alpha_func;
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
        if (i == STAGE_VERTEX) {
            for (int a = 0; a < 32; a++) key.attr_kind[a] = (uint8_t)((attr_kind_key >> (a * 2)) & 3u);
        } else if (i == STAGE_FRAGMENT) {
            key.vs_out_mask = wp->vs_out_mask;
            key.alpha_func = (alpha_func >= 1 && alpha_func <= 7) ? alpha_func : 0;
        }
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
            wp->fs_uses_discard = si->uses_discard || (key.alpha_func >= 1 && key.alpha_func <= 7);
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

void wgpu_program_ensure_translated(const NvnProgram *p) {
    if (!p || !g_wgpu.ready) return;
    if (!p->backend) wgpu_program_register(p);
    WgpuProgram *wp = (WgpuProgram *)p->backend;
    if (!wp || wp->translated) return;
    translate_program_variant(p, wp, 0, 0);
}

const WgpuProgram *wgpu_program_get_variant(const NvnProgram *p, uint64_t attr_kind_key, uint8_t alpha_func) {
    if (!p || !g_wgpu.ready) return NULL;
    if (!p->backend) wgpu_program_register(p);
    WgpuProgram *base = (WgpuProgram *)p->backend;
    if (!base) return NULL;
    uint8_t af = (alpha_func >= 1 && alpha_func <= 7) ? alpha_func : 0;
    if (!base->translated) {
        translate_program_variant(p, base, attr_kind_key, af);
        return base;
    }
    // Only mask by attributes actually read by the vertex shader so unrelated slots don't clone variants.
    uint64_t mask = 0;
    for (int i = 0; i < 32; i++) {
        if (base->vs_attr_mask & (1u << i)) mask |= (3ull << (i * 2));
    }
    uint64_t want = attr_kind_key & mask;
    for (WgpuProgram *v = base; v; v = v->next) {
        if ((v->attr_kind_key & mask) == want && v->alpha_func == af) return v;
    }
    WgpuProgram *nv = (WgpuProgram *)calloc(1, sizeof(*nv));
    if (!nv) return base;
    nv->stage_mask = base->stage_mask;
    nv->vs_hash = base->vs_hash ^ (want * 0x9E3779B97F4A7C15ull);
    nv->fs_hash = base->fs_hash ^ ((uint64_t)af * 0xBF58476D1CE4E5B9ull);
    nv->cs_hash = base->cs_hash;
    translate_program_variant(p, nv, want, af);
    nv->next = base->next;
    base->next = nv;
    return nv;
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
