// WebGPU texture and sampler management for MHGURecomp's NVN backend.
#if !defined(MHGU_NULL_BACKEND) && defined(__EMSCRIPTEN__)

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "wgpu_internal.h"
#include "../astc.h"
#include "../bcn.h"
#include "../../config.h"
#include "../../log.h"

static pthread_mutex_t g_tex_lock = PTHREAD_MUTEX_INITIALIZER;
static WgpuTexture *g_deferred_tex[512];
static int g_ndeferred_tex;

static bool tex_dims_valid(const NvnTexture *tex) {
    return tex && tex->width > 0 && tex->width <= 8192 &&
           tex->height > 0 && tex->height <= 8192 &&
           tex->depth <= 4096 && tex->levels <= 16;
}

static uint64_t tex_fast_hash(const uint8_t *p, uint64_t n, bool full) {
    uint64_t h = 0x9E3779B97F4A7C15ull ^ n;
    if (full && n <= (2u << 20)) {
        uint64_t i = 0;
        for (; i + 8 <= n; i += 8) {
            uint64_t v;
            memcpy(&v, p + i, 8);
            h = (h ^ v) * 0x100000001B3ull;
            h ^= h >> 29;
        }
        for (; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull;
        return h ^ (h >> 31);
    }
    uint64_t step = n > 8192 ? n / 8192 : 1;
    for (uint64_t i = 0; i < n; i += step) {
        h = (h ^ p[i]) * 1099511628211ull;
    }
    if (n >= 8) {
        uint64_t tail;
        memcpy(&tail, p + n - 8, 8);
        h = (h ^ tail) * 0x100000001B3ull;
    }
    return h ^ (h >> 31);
}

WGPUTextureFormat wgpu_nvn_format(uint32_t f, bool *is_depth, bool *needs_decode) {
    if (is_depth) *is_depth = false;
    if (needs_decode) *needs_decode = false;

    switch (f) {
        // R8 / R16 / R32 (exact order matching runtime/nvn/vulkan/textures.c)
        case 0x01: return WGPUTextureFormat_R8Unorm;
        case 0x02: return WGPUTextureFormat_R8Snorm;
        case 0x03: return WGPUTextureFormat_R8Uint;
        case 0x04: return WGPUTextureFormat_R8Sint;
        case 0x05: return WGPUTextureFormat_R16Float;
        case 0x06: return WGPUTextureFormat_R16Unorm;
        case 0x07: return WGPUTextureFormat_R16Snorm;
        case 0x08: return WGPUTextureFormat_R16Uint;
        case 0x09: return WGPUTextureFormat_R16Sint;
        case 0x0A: return WGPUTextureFormat_R32Float;
        case 0x0B: return WGPUTextureFormat_R32Uint;
        case 0x0C: return WGPUTextureFormat_R32Sint;
        // RG8 / RG16 / RG32
        case 0x0D: return WGPUTextureFormat_RG8Unorm;
        case 0x0E: return WGPUTextureFormat_RG8Snorm;
        case 0x0F: return WGPUTextureFormat_RG8Uint;
        case 0x10: return WGPUTextureFormat_RG8Sint;
        case 0x11: return WGPUTextureFormat_RG16Float;
        case 0x12: return WGPUTextureFormat_RG16Unorm;
        case 0x13: return WGPUTextureFormat_RG16Snorm;
        case 0x14: return WGPUTextureFormat_RG16Uint;
        case 0x15: return WGPUTextureFormat_RG16Sint;
        case 0x16: return WGPUTextureFormat_RG32Float;
        case 0x17: return WGPUTextureFormat_RG32Uint;
        case 0x18: return WGPUTextureFormat_RG32Sint;
        // RGBA8 / RGBA16 / RGBA32
        case 0x25: case 0x6D: return WGPUTextureFormat_RGBA8Unorm;
        case 0x26: case 0x6E: return WGPUTextureFormat_RGBA8Snorm;
        case 0x27: case 0x6F: return WGPUTextureFormat_RGBA8Uint;
        case 0x28: case 0x70: return WGPUTextureFormat_RGBA8Sint;
        case 0x29: case 0x71: return WGPUTextureFormat_RGBA16Float;
        case 0x2A: return WGPUTextureFormat_RGBA16Unorm;
        case 0x2B: return WGPUTextureFormat_RGBA16Snorm;
        case 0x2C: return WGPUTextureFormat_RGBA16Uint;
        case 0x2D: return WGPUTextureFormat_RGBA16Sint;
        case 0x2E: case 0x76: return WGPUTextureFormat_RGBA32Float;
        case 0x2F: return WGPUTextureFormat_RGBA32Uint;
        case 0x30: return WGPUTextureFormat_RGBA32Sint;
        // sRGB & packed
        case 0x37: case 0x38: return WGPUTextureFormat_RGBA8UnormSrgb;
        case 0x3D: return WGPUTextureFormat_RGB10A2Unorm;
        case 0x3E: return WGPUTextureFormat_RGB10A2Uint;
        case 0x3F: return WGPUTextureFormat_RG11B10Ufloat;
        case 0x40: return WGPUTextureFormat_RGB9E5Ufloat;
        // BGRA8
        case 0x98: case 0x99: return WGPUTextureFormat_BGRA8Unorm;
        case 0x9A: case 0x9B: return WGPUTextureFormat_BGRA8UnormSrgb;
        // Depth / stencil
        case 0x31:
            if (is_depth) *is_depth = true;
            return WGPUTextureFormat_Stencil8;
        case 0x32:
            if (is_depth) *is_depth = true;
            return WGPUTextureFormat_Depth16Unorm;
        case 0x33:
        case 0x34:
            if (is_depth) *is_depth = true;
            return WGPUTextureFormat_Depth32Float;
        case 0x35:
            if (is_depth) *is_depth = true;
            return WGPUTextureFormat_Depth24PlusStencil8;
        case 0x36:
            if (is_depth) *is_depth = true;
            return WGPUTextureFormat_Depth32FloatStencil8;
        // BC1 - BC7 (native if adapter has texture-compression-bc, else CPU decode to RGBA8)
        case 0x41: case 0x42:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC1RGBAUnorm;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        case 0x45: case 0x46:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC1RGBAUnormSrgb;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8UnormSrgb;
        case 0x43:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC2RGBAUnorm;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        case 0x47:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC2RGBAUnormSrgb;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8UnormSrgb;
        case 0x44:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC3RGBAUnorm;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        case 0x48:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC3RGBAUnormSrgb;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8UnormSrgb;
        case 0x49: case 0x4A:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC4RUnorm;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        case 0x4B: case 0x4C:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC5RGUnorm;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        case 0x4D:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC7RGBAUnorm;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        case 0x4E:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC7RGBAUnormSrgb;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8UnormSrgb;
        case 0x4F:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC6HRGBFloat;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        case 0x50:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC6HRGBUfloat;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        default:
            // ASTC (0x79..0x94) -> decode to RGBA8 on CPU unless hardware ASTC is enabled
            if (f >= 0x79 && f <= 0x94) {
                if (needs_decode) *needs_decode = true;
                return (f >= 0x87) ? WGPUTextureFormat_RGBA8UnormSrgb : WGPUTextureFormat_RGBA8Unorm;
            }
            return WGPUTextureFormat_RGBA8Unorm;
    }
}

static bool fmt_is_uint(WGPUTextureFormat fmt) {
    return fmt == WGPUTextureFormat_R8Uint || fmt == WGPUTextureFormat_R16Uint || fmt == WGPUTextureFormat_R32Uint ||
           fmt == WGPUTextureFormat_RG8Uint || fmt == WGPUTextureFormat_RG16Uint || fmt == WGPUTextureFormat_RG32Uint ||
           fmt == WGPUTextureFormat_RGBA8Uint || fmt == WGPUTextureFormat_RGBA16Uint || fmt == WGPUTextureFormat_RGBA32Uint ||
           fmt == WGPUTextureFormat_RGB10A2Uint;
}

static bool fmt_is_sint(WGPUTextureFormat fmt) {
    return fmt == WGPUTextureFormat_R8Sint || fmt == WGPUTextureFormat_R16Sint || fmt == WGPUTextureFormat_R32Sint ||
           fmt == WGPUTextureFormat_RG8Sint || fmt == WGPUTextureFormat_RG16Sint || fmt == WGPUTextureFormat_RG32Sint ||
           fmt == WGPUTextureFormat_RGBA8Sint || fmt == WGPUTextureFormat_RGBA16Sint || fmt == WGPUTextureFormat_RGBA32Sint;
}

WgpuTexture *wgpu_tex_get(NvnTexture *tex) {
    if (!tex_dims_valid(tex) || !g_wgpu.ready) return NULL;
    pthread_mutex_lock(&g_tex_lock);
    if (tex->backend) {
        WgpuTexture *existing = (WgpuTexture *)tex->backend;
        pthread_mutex_unlock(&g_tex_lock);
        return existing;
    }
    pthread_mutex_unlock(&g_tex_lock);

    bool is_depth = false;
    bool needs_decode = false;
    WGPUTextureFormat fmt = wgpu_nvn_format(tex->format, &is_depth, &needs_decode);

    WgpuTexture *wt = (WgpuTexture *)calloc(1, sizeof(*wt));
    if (!wt) return NULL;

    uint32_t tw = tex->width ? tex->width : 1;
    uint32_t th = tex->height ? tex->height : 1;
    uint32_t depth = 1, layers = 1;
    WGPUTextureDimension dim = WGPUTextureDimension_2D;
    WGPUTextureViewDimension vdim = WGPUTextureViewDimension_2D;
    switch (tex->target) {
        case 0: dim = WGPUTextureDimension_1D; vdim = WGPUTextureViewDimension_1D; th = 1; break;
        case 2: dim = WGPUTextureDimension_3D; vdim = WGPUTextureViewDimension_3D; depth = tex->depth ? tex->depth : 1; break;
        case 3: layers = tex->height ? tex->height : 1; th = 1; vdim = WGPUTextureViewDimension_2DArray; break;
        case 4:
        case 6: layers = tex->depth ? tex->depth : 1; vdim = WGPUTextureViewDimension_2DArray; break;
        case 8: layers = 6; vdim = WGPUTextureViewDimension_Cube; break;
        case 9: layers = tex->depth >= 6 ? tex->depth : 6; vdim = WGPUTextureViewDimension_CubeArray; break;
        default: break;
    }
    uint32_t levels = tex->levels ? tex->levels : 1;
    {
        uint32_t max_l = 1, sz = tw > th ? tw : th;
        if (depth > sz) sz = depth;
        while (sz > 1) { sz >>= 1; max_l++; }
        if (levels > max_l) levels = max_l;
    }

    wt->format = fmt;
    wt->view_dim = vdim;
    wt->width = tw;
    wt->height = th;
    wt->depth = depth;
    wt->layers = layers;
    wt->levels = levels;
    wt->nvn_format = tex->format;
    wt->is_depth = is_depth;
    wt->is_uint = fmt_is_uint(fmt);
    wt->is_sint = fmt_is_sint(fmt);
    wt->is_dynamic = ((tex->flags & 0x10) != 0) || (tex->format == 0x2E) || (tex->format == 0x76);
    wt->needs_astc_decode = needs_decode;

    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.size = (WGPUExtent3D){wt->width, wt->height, (dim == WGPUTextureDimension_3D) ? wt->depth : wt->layers};
    td.mipLevelCount = wt->levels;
    td.sampleCount = 1;
    td.dimension = dim;
    td.format = fmt;
    td.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
    if (dim == WGPUTextureDimension_2D && layers == 1 &&
        (is_depth || fmt == WGPUTextureFormat_RGBA8Unorm || fmt == WGPUTextureFormat_RGBA8UnormSrgb ||
         fmt == WGPUTextureFormat_BGRA8Unorm || fmt == WGPUTextureFormat_BGRA8UnormSrgb ||
         fmt == WGPUTextureFormat_RGBA16Float || fmt == WGPUTextureFormat_R16Float ||
         fmt == WGPUTextureFormat_RG16Float || fmt == WGPUTextureFormat_R32Float)) {
        td.usage |= WGPUTextureUsage_RenderAttachment;
    }

    wt->texture = wgpuDeviceCreateTexture(g_wgpu.device, &td);
    if (!wt->texture) {
        free(wt);
        return NULL;
    }
    WGPUTextureViewDescriptor vdesc = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
    vdesc.dimension = vdim;
    vdesc.format = fmt;
    vdesc.baseMipLevel = 0;
    vdesc.mipLevelCount = wt->levels;
    vdesc.baseArrayLayer = 0;
    vdesc.arrayLayerCount = (dim == WGPUTextureDimension_3D) ? 1 : wt->layers;
    wt->view = wgpuTextureCreateView(wt->texture, &vdesc);
    if (is_depth && fmt != WGPUTextureFormat_Stencil8 && dim == WGPUTextureDimension_2D && layers == 1) {
        WGPUTextureViewDescriptor tvd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        tvd.format = (fmt == WGPUTextureFormat_Depth24PlusStencil8) ? WGPUTextureFormat_Depth24Plus
                   : (fmt == WGPUTextureFormat_Depth32FloatStencil8) ? WGPUTextureFormat_Depth32Float
                   : fmt;
        tvd.dimension = WGPUTextureViewDimension_2D;
        tvd.baseMipLevel = 0;
        tvd.mipLevelCount = 1;
        tvd.baseArrayLayer = 0;
        tvd.arrayLayerCount = 1;
        tvd.aspect = WGPUTextureAspect_DepthOnly;
        wt->depth_sample_view = wgpuTextureCreateView(wt->texture, &tvd);
    }
    pthread_mutex_lock(&g_tex_lock);
    if (tex->backend) {
        WgpuTexture *existing = (WgpuTexture *)tex->backend;
        pthread_mutex_unlock(&g_tex_lock);
        if (wt->depth_float_view) wgpuTextureViewRelease(wt->depth_float_view);
        if (wt->depth_float_tex) wgpuTextureRelease(wt->depth_float_tex);
        if (wt->snap_view) wgpuTextureViewRelease(wt->snap_view);
        if (wt->snap_tex) wgpuTextureRelease(wt->snap_tex);
        if (wt->depth_sample_view) wgpuTextureViewRelease(wt->depth_sample_view);
        if (wt->view) wgpuTextureViewRelease(wt->view);
        if (wt->texture) wgpuTextureRelease(wt->texture);
        free(wt);
        return existing;
    }
    tex->backend = wt;
    g_wgpu.textures_created++;
    pthread_mutex_unlock(&g_tex_lock);
    return wt;
}

static int bcn_kind_for_nvn(uint32_t f) {
    switch (f) {
        case 0x41: case 0x42: case 0x45: case 0x46: return BCN_BC1;
        case 0x43: case 0x47: return BCN_BC2;
        case 0x44: case 0x48: return BCN_BC3;
        case 0x49: return BCN_BC4U;
        case 0x4A: return BCN_BC4S;
        case 0x4B: return BCN_BC5U;
        case 0x4C: return BCN_BC5S;
        default: return BCN_NONE;
    }
}

void wgpu_tex_upload(NvnTexture *tex, WgpuTexture *wt) {
    if (!tex || !wt || !tex->addr || !g_wgpu.queue) return;
    if (wt->is_depth) return;

    const FormatInfo *fi = nvn_format_info(tex->format);
    if (!fi || !fi->bpb) return;

    uint64_t layer_stride = tegra_layer_size(&tex->layout);
    uint32_t nlayers = wt->layers ? wt->layers : 1;
    uint32_t nlevels = wt->levels ? wt->levels : 1;
    if (tex->stride) nlevels = 1; // linear textures have a single level

    uint8_t *deswizzled = NULL;
    size_t deswizzle_cap = 0;

    for (uint32_t lv = 0; lv < nlevels; lv++) {
        LevelLayout l = tegra_level(&tex->layout, lv);
        if (!l.wb || !l.hb || !l.w || !l.h) continue;
        uint32_t lw = l.w;
        uint32_t lh = l.h;
        uint32_t ld = l.d ? l.d : 1;
        if (wt->view_dim == WGPUTextureViewDimension_1D) lh = 1;
        if (wt->view_dim != WGPUTextureViewDimension_3D) ld = 1;

        size_t lin_sz = (size_t)l.wb * l.hb * ld * fi->bpb;
        if (!tex->stride && lin_sz > deswizzle_cap && lin_sz <= (64u << 20)) {
            uint8_t *nb = (uint8_t *)realloc(deswizzled, lin_sz);
            if (nb) { deswizzled = nb; deswizzle_cap = lin_sz; }
        }

        uint32_t linear_row_bytes = tex->stride ? (uint32_t)tex->stride : (l.wb * fi->bpb);

        for (uint32_t layer = 0; layer < nlayers; layer++) {
            uint64_t g_off = (uint64_t)layer * layer_stride + l.offset;
            uint64_t need_bytes = tex->stride ? ((uint64_t)linear_row_bytes * lh * ld) : lin_sz;
            if (tex->addr >= GUEST_SPACE || g_off > GUEST_SPACE - tex->addr) continue;
            if (need_bytes > GUEST_SPACE - (tex->addr + g_off)) continue;

            const uint8_t *raw_src = (const uint8_t *)G2H((uint32_t)(tex->addr + g_off));
            const uint8_t *src = raw_src;
            if (!tex->stride && deswizzled && lin_sz <= deswizzle_cap) {
                tegra_deswizzle(raw_src, deswizzled, l.wb, l.hb, ld, fi->bpb, l.block_height_log2, l.block_depth_log2);
                src = deswizzled;
            }

            WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
            dst.texture = wt->texture;
            dst.mipLevel = lv;
            dst.origin = (WGPUOrigin3D){0, 0, layer};

            WGPUExtent3D extent = {lw, lh, ld};
            WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
            layout.rowsPerImage = lh;

            if (fi->kind == FMT_COMPRESSED && wt->needs_astc_decode) {
                if (tex->format >= 0x79 && tex->format <= 0x94) {
                    bool srgb = tex->format >= 0x87;
                    size_t out_bytes = (size_t)lw * lh * 4;
                    uint8_t *rgba = (uint8_t *)malloc(out_bytes);
                    if (rgba) {
                        astc_decode_ldr(src, lw, lh, fi->bw, fi->bh, srgb, rgba);
                        layout.bytesPerRow = lw * 4;
                        wgpuQueueWriteTexture(g_wgpu.queue, &dst, rgba, out_bytes, &layout, &extent);
                        free(rgba);
                    }
                    continue;
                }
                int bkind = bcn_kind_for_nvn(tex->format);
                if (bkind != BCN_NONE && bcn_texel_size(bkind) == 4) {
                    size_t out_bytes = (size_t)lw * lh * 4;
                    uint8_t *rgba = (uint8_t *)malloc(out_bytes);
                    if (rgba) {
                        bcn_decode(bkind, src, lw, lh, rgba);
                        layout.bytesPerRow = lw * 4;
                        wgpuQueueWriteTexture(g_wgpu.queue, &dst, rgba, out_bytes, &layout, &extent);
                        free(rgba);
                    }
                }
                continue;
            }

            if (fi->kind == FMT_COMPRESSED) {
                uint32_t bx = (lw + fi->bw - 1) / fi->bw;
                uint32_t by = (lh + fi->bh - 1) / fi->bh;
                uint32_t bytes_per_row = bx * fi->bpb;
                size_t size = (size_t)bytes_per_row * by * ld;
                extent.width = bx * fi->bw;
                extent.height = by * fi->bh;
                layout.bytesPerRow = bytes_per_row;
                layout.rowsPerImage = by;
                wgpuQueueWriteTexture(g_wgpu.queue, &dst, src, size, &layout, &extent);
                continue;
            }

            if (fi->kind != FMT_COLOR) continue;

            uint64_t size = (uint64_t)linear_row_bytes * lh * ld;
            layout.bytesPerRow = linear_row_bytes;
            wgpuQueueWriteTexture(g_wgpu.queue, &dst, src, (size_t)size, &layout, &extent);
        }
    }
    wt->uploaded = true;
    free(deswizzled);
}

void wgpu_tex_sync(NvnTexture *tex, WgpuTexture *wt, uint64_t frame) {
    if (!tex_dims_valid(tex) || !wt || wt->is_depth || wt->is_rt || !tex->addr || tex->addr >= GUEST_SPACE) return;
    if (wt->uploaded && wt->checked_frame == frame) return;
    bool is_prompt = false;
    { bool prompts_is_copy(uint32_t); is_prompt = prompts_is_copy((uint32_t)tex->addr); }
    // Check dynamic textures (bone palettes, CPU-written atlases, button prompt sheets) every frame; static every 8th.
    if (wt->uploaded && !wt->is_dynamic && !is_prompt && !tex->stride && ((frame + ((uintptr_t)wt >> 5)) & 7)) return;
    wt->checked_frame = frame;

    const FormatInfo *fi = nvn_format_info(tex->format);
    if (!fi || !fi->bpb) return;
    uint32_t nlayers = wt->layers ? wt->layers : 1;
    uint64_t check_bytes = tex->stride
        ? ((uint64_t)tex->stride * wt->height * wt->depth * nlayers)
        : tegra_total_size(&tex->layout);
    if (!check_bytes || check_bytes > GUEST_SPACE - tex->addr) return;

    const uint8_t *mem = (const uint8_t *)G2H((uint32_t)tex->addr);
    bool full = wt->is_dynamic || is_prompt || !wt->uploaded || (check_bytes <= (256u << 10));
    uint64_t h = tex_fast_hash(mem, check_bytes, full);
    if (wt->uploaded && h == wt->content_hash) return;
    wt->content_hash = h;
    // Notify hle/prompts.c so button glyphs can be overwritten with keyboard/mouse icons.
    { void prompts_texture_seen(uint32_t, const uint8_t *, uint64_t); prompts_texture_seen((uint32_t)tex->addr, mem, check_bytes); }
    wgpu_tex_upload(tex, wt);
}

void wgpu_tex_destroy(NvnTexture *tex) {
    if (!tex) return;
    pthread_mutex_lock(&g_tex_lock);
    WgpuTexture *wt = (WgpuTexture *)tex->backend;
    tex->backend = NULL;
    if (wt) {
        if (g_ndeferred_tex < 512) {
            g_deferred_tex[g_ndeferred_tex++] = wt;
        } else {
            pthread_mutex_unlock(&g_tex_lock);
            if (wt->depth_float_view) wgpuTextureViewRelease(wt->depth_float_view);
            if (wt->depth_float_tex) wgpuTextureRelease(wt->depth_float_tex);
            if (wt->snap_view) wgpuTextureViewRelease(wt->snap_view);
            if (wt->snap_tex) wgpuTextureRelease(wt->snap_tex);
            if (wt->depth_sample_view) wgpuTextureViewRelease(wt->depth_sample_view);
            if (wt->view) wgpuTextureViewRelease(wt->view);
            if (wt->texture) wgpuTextureRelease(wt->texture);
            free(wt);
            return;
        }
    }
    pthread_mutex_unlock(&g_tex_lock);
}

void wgpu_tex_collect_deferred(void) {
    WgpuTexture *batch[64];
    int n = 0;
    pthread_mutex_lock(&g_tex_lock);
    while (g_ndeferred_tex > 0 && n < 64) {
        batch[n++] = g_deferred_tex[--g_ndeferred_tex];
    }
    pthread_mutex_unlock(&g_tex_lock);
    for (int i = 0; i < n; i++) {
        WgpuTexture *wt = batch[i];
        if (wt->depth_float_view) wgpuTextureViewRelease(wt->depth_float_view);
        if (wt->depth_float_tex) wgpuTextureRelease(wt->depth_float_tex);
        if (wt->snap_view) wgpuTextureViewRelease(wt->snap_view);
        if (wt->snap_tex) wgpuTextureRelease(wt->snap_tex);
        if (wt->depth_sample_view) wgpuTextureViewRelease(wt->depth_sample_view);
        if (wt->view) wgpuTextureViewRelease(wt->view);
        if (wt->texture) wgpuTextureRelease(wt->texture);
        free(wt);
    }
}

static WGPUFilterMode map_mag_filter(uint32_t f) {
    return (f == 1) ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest;
}

static WGPUFilterMode map_min_filter(uint32_t f) {
    return (f == 1 || f == 3 || f == 5) ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest;
}

static WGPUMipmapFilterMode map_mip_filter(uint32_t f) {
    return (f == 4 || f == 5) ? WGPUMipmapFilterMode_Linear : WGPUMipmapFilterMode_Nearest;
}

static WGPUAddressMode map_wrap(uint32_t w) {
    switch (w) {
        case 1: return WGPUAddressMode_Repeat;
        case 2: case 3: case 6: return WGPUAddressMode_MirrorRepeat;
        case 0: case 4: case 5: case 7: default: return WGPUAddressMode_ClampToEdge;
    }
}

static WGPUCompareFunction map_samp_compare(uint32_t c) {
    switch (c) {
        case 1: return WGPUCompareFunction_Never;
        case 2: return WGPUCompareFunction_Less;
        case 3: return WGPUCompareFunction_Equal;
        case 4: return WGPUCompareFunction_LessEqual;
        case 5: return WGPUCompareFunction_Greater;
        case 6: return WGPUCompareFunction_NotEqual;
        case 7: return WGPUCompareFunction_GreaterEqual;
        default: return WGPUCompareFunction_LessEqual;
    }
}

static WGPUSampler create_wgpu_sampler(const NvnSamplerDesc *s, bool want_cmp) {
    if (!s || !g_wgpu.device) return NULL;
    WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
    uint32_t mf = s->min_filter;
    sd.minFilter = map_min_filter(mf);
    sd.magFilter = map_mag_filter(s->mag_filter);
    sd.mipmapFilter = map_mip_filter(mf);
    sd.addressModeU = map_wrap(s->wrap[0]);
    sd.addressModeV = map_wrap(s->wrap[1]);
    sd.addressModeW = map_wrap(s->wrap[2]);
    sd.lodMinClamp = s->lod_min;
    float max_lod = s->lod_max > 1000.0f ? 32.0f : s->lod_max;
    if (mf <= 1) max_lod = sd.lodMinClamp + 0.25f;
    if (max_lod < sd.lodMinClamp) max_lod = sd.lodMinClamp;
    sd.lodMaxClamp = max_lod;
    int af = config_live_aniso();
    float aniso = s->max_aniso >= 1.0f ? s->max_aniso : 1.0f;
    if (af == 0) aniso = 1.0f;
    else if (!want_cmp && !s->compare_mode && af > aniso &&
             sd.magFilter == WGPUFilterMode_Linear &&
             sd.minFilter == WGPUFilterMode_Linear &&
             sd.mipmapFilter == WGPUMipmapFilterMode_Linear) {
        aniso = (float)af;
    }
    if (aniso > 16.0f) aniso = 16.0f;
    sd.maxAnisotropy = (uint16_t)aniso;
    if (want_cmp) {
        sd.compare = s->compare_mode ? map_samp_compare(s->compare_func) : WGPUCompareFunction_LessEqual;
    }
    return wgpuDeviceCreateSampler(g_wgpu.device, &sd);
}

WGPUSampler wgpu_sampler_get(const NvnSamplerDesc *s) {
    if (!s || !g_wgpu.device) return NULL;
    if (s->backend) return (WGPUSampler)s->backend;
    WGPUSampler samp = create_wgpu_sampler(s, false);
    ((NvnSamplerDesc *)s)->backend = samp;
    return samp;
}

WGPUSampler wgpu_sampler_get_cmp(const NvnSamplerDesc *s) {
    if (!s || !g_wgpu.device) return NULL;
    static struct { NvnSamplerDesc key; WGPUSampler samp; } cache[32];
    static int ncache;
    for (int i = 0; i < ncache; i++) {
        if (cache[i].key.min_filter == s->min_filter &&
            cache[i].key.mag_filter == s->mag_filter &&
            cache[i].key.wrap[0] == s->wrap[0] &&
            cache[i].key.wrap[1] == s->wrap[1] &&
            cache[i].key.compare_mode == s->compare_mode &&
            cache[i].key.compare_func == s->compare_func) {
            return cache[i].samp;
        }
    }
    WGPUSampler samp = create_wgpu_sampler(s, true);
    if (samp && ncache < 32) {
        cache[ncache].key = *s;
        cache[ncache].samp = samp;
        ncache++;
    }
    return samp;
}

void wgpu_sampler_destroy(NvnSamplerDesc *s) {
    if (!s || !s->backend) return;
    wgpuSamplerRelease((WGPUSampler)s->backend);
    s->backend = NULL;
}

#endif // !MHGU_NULL_BACKEND && __EMSCRIPTEN__
