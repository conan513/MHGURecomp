// WebGPU texture and sampler management for MHGURecomp's NVN backend.
#if !defined(MHGU_NULL_BACKEND) && defined(__EMSCRIPTEN__)

#include <stdlib.h>
#include <string.h>

#include "wgpu_internal.h"
#include "../astc.h"
#include "../bcn.h"
#include "../../log.h"

WGPUTextureFormat wgpu_nvn_format(uint32_t f, bool *is_depth, bool *needs_decode) {
    if (is_depth) *is_depth = false;
    if (needs_decode) *needs_decode = false;

    switch (f) {
        // R8 / R16 / R32
        case 0x01: return WGPUTextureFormat_R8Unorm;
        case 0x02: return WGPUTextureFormat_R8Snorm;
        case 0x03: return WGPUTextureFormat_R8Uint;
        case 0x04: return WGPUTextureFormat_R8Sint;
        case 0x05: return WGPUTextureFormat_R16Unorm;
        case 0x06: return WGPUTextureFormat_R16Snorm;
        case 0x07: return WGPUTextureFormat_R16Uint;
        case 0x08: return WGPUTextureFormat_R16Sint;
        case 0x09: return WGPUTextureFormat_R16Float;
        case 0x0A: return WGPUTextureFormat_R32Uint;
        case 0x0B: return WGPUTextureFormat_R32Sint;
        case 0x0C: return WGPUTextureFormat_R32Float;
        // RG8 / RG16 / RG32
        case 0x0D: return WGPUTextureFormat_RG8Unorm;
        case 0x0E: return WGPUTextureFormat_RG8Snorm;
        case 0x0F: return WGPUTextureFormat_RG8Uint;
        case 0x10: return WGPUTextureFormat_RG8Sint;
        case 0x11: return WGPUTextureFormat_RG16Unorm;
        case 0x12: return WGPUTextureFormat_RG16Snorm;
        case 0x13: return WGPUTextureFormat_RG16Uint;
        case 0x14: return WGPUTextureFormat_RG16Sint;
        case 0x15: return WGPUTextureFormat_RG16Float;
        case 0x16: return WGPUTextureFormat_RG32Uint;
        case 0x17: return WGPUTextureFormat_RG32Sint;
        case 0x18: return WGPUTextureFormat_RG32Float;
        // RGBA8 / RGBA16 / RGBA32
        case 0x25: case 0x6D: return WGPUTextureFormat_RGBA8Unorm;
        case 0x26: case 0x6E: return WGPUTextureFormat_RGBA8Snorm;
        case 0x27: case 0x6F: return WGPUTextureFormat_RGBA8Uint;
        case 0x28: case 0x70: return WGPUTextureFormat_RGBA8Sint;
        case 0x29: return WGPUTextureFormat_RGBA16Unorm;
        case 0x2A: return WGPUTextureFormat_RGBA16Snorm;
        case 0x2B: return WGPUTextureFormat_RGBA16Uint;
        case 0x2C: return WGPUTextureFormat_RGBA16Sint;
        case 0x2D: return WGPUTextureFormat_RGBA16Float;
        case 0x2E: return WGPUTextureFormat_RGBA32Uint;
        case 0x2F: return WGPUTextureFormat_RGBA32Sint;
        case 0x30: return WGPUTextureFormat_RGBA32Float;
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
        case 0x4D: case 0x4E:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC6HRGBUfloat;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        case 0x4F:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC7RGBAUnorm;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8Unorm;
        case 0x50:
            if (g_wgpu.feat_bc) return WGPUTextureFormat_BC7RGBAUnormSrgb;
            if (needs_decode) *needs_decode = true;
            return WGPUTextureFormat_RGBA8UnormSrgb;
        default:
            // ASTC (0x79..0x94) -> decode to RGBA8 on CPU unless hardware ASTC is enabled
            if (f >= 0x79 && f <= 0x94) {
                if (needs_decode) *needs_decode = true;
                return (f >= 0x87) ? WGPUTextureFormat_RGBA8UnormSrgb : WGPUTextureFormat_RGBA8Unorm;
            }
            return WGPUTextureFormat_RGBA8Unorm;
    }
}

WgpuTexture *wgpu_tex_get(NvnTexture *tex) {
    if (!tex || !g_wgpu.ready || !tex->width || !tex->height) return NULL;
    if (tex->backend) return (WgpuTexture *)tex->backend;

    bool is_depth = false;
    bool needs_decode = false;
    WGPUTextureFormat fmt = wgpu_nvn_format(tex->format, &is_depth, &needs_decode);

    WgpuTexture *wt = (WgpuTexture *)calloc(1, sizeof(*wt));
    if (!wt) return NULL;

    wt->format = fmt;
    wt->width = tex->width;
    wt->height = tex->height;
    wt->depth = tex->depth ? tex->depth : 1;
    wt->levels = tex->levels ? tex->levels : 1;
    wt->nvn_format = tex->format;
    wt->is_depth = is_depth;
    wt->needs_astc_decode = needs_decode;

    WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.size = (WGPUExtent3D){wt->width, wt->height, wt->depth};
    td.mipLevelCount = wt->levels;
    td.sampleCount = 1;
    td.dimension = (wt->depth > 1) ? WGPUTextureDimension_3D : WGPUTextureDimension_2D;
    td.format = fmt;
    td.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc;
    if (is_depth || fmt == WGPUTextureFormat_RGBA8Unorm || fmt == WGPUTextureFormat_RGBA8UnormSrgb ||
        fmt == WGPUTextureFormat_BGRA8Unorm || fmt == WGPUTextureFormat_BGRA8UnormSrgb ||
        fmt == WGPUTextureFormat_RGBA16Float || fmt == WGPUTextureFormat_R16Float ||
        fmt == WGPUTextureFormat_RG16Float || fmt == WGPUTextureFormat_R32Float) {
        td.usage |= WGPUTextureUsage_RenderAttachment;
    }

    wt->texture = wgpuDeviceCreateTexture(g_wgpu.device, &td);
    if (!wt->texture) {
        free(wt);
        return NULL;
    }
    wt->view = wgpuTextureCreateView(wt->texture, NULL);
    if (is_depth && fmt != WGPUTextureFormat_Stencil8) {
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
    tex->backend = wt;
    g_wgpu.textures_created++;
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

    LevelLayout l = tegra_level(&tex->layout, 0);
    if (!l.wb || !l.hb) return;

    const uint8_t *raw_src = (const uint8_t *)G2H((uint32_t)tex->addr);
    const uint8_t *src = raw_src;
    uint8_t *deswizzled = NULL;
    uint32_t linear_row_bytes = tex->stride ? (uint32_t)tex->stride : (l.wb * fi->bpb);
    if (!tex->stride) {
        size_t lin_sz = (size_t)l.wb * l.hb * fi->bpb;
        if (lin_sz > 0 && lin_sz <= (64u << 20)) {
            deswizzled = (uint8_t *)malloc(lin_sz);
            if (deswizzled) {
                tegra_deswizzle(raw_src, deswizzled, l.wb, l.hb, 1, fi->bpb, l.block_height_log2, l.block_depth_log2);
                src = deswizzled;
            }
        }
    }

    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture = wt->texture;
    dst.mipLevel = 0;

    WGPUExtent3D extent = {wt->width, wt->height, 1};
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.rowsPerImage = wt->height;

    if (fi->kind == FMT_COMPRESSED && wt->needs_astc_decode) {
        if (tex->format >= 0x79 && tex->format <= 0x94) {
            bool srgb = tex->format >= 0x87;
            size_t out_bytes = (size_t)wt->width * wt->height * 4;
            uint8_t *rgba = (uint8_t *)malloc(out_bytes);
            if (rgba) {
                astc_decode_ldr(src, wt->width, wt->height, fi->bw, fi->bh, srgb, rgba);
                layout.bytesPerRow = wt->width * 4;
                wgpuQueueWriteTexture(g_wgpu.queue, &dst, rgba, out_bytes, &layout, &extent);
                free(rgba);
                wt->uploaded = true;
            }
            free(deswizzled);
            return;
        }
        int bkind = bcn_kind_for_nvn(tex->format);
        if (bkind != BCN_NONE) {
            uint32_t bpp = bcn_texel_size(bkind);
            if (bpp == 4) {
                size_t out_bytes = (size_t)wt->width * wt->height * 4;
                uint8_t *rgba = (uint8_t *)malloc(out_bytes);
                if (rgba) {
                    bcn_decode(bkind, src, wt->width, wt->height, rgba);
                    layout.bytesPerRow = wt->width * 4;
                    wgpuQueueWriteTexture(g_wgpu.queue, &dst, rgba, out_bytes, &layout, &extent);
                    free(rgba);
                    wt->uploaded = true;
                }
            }
            free(deswizzled);
            return;
        }
        free(deswizzled);
        return;
    }

    if (fi->kind == FMT_COMPRESSED) {
        uint32_t bx = (wt->width + fi->bw - 1) / fi->bw;
        uint32_t by = (wt->height + fi->bh - 1) / fi->bh;
        uint32_t bytes_per_row = bx * fi->bpb;
        size_t size = (size_t)bytes_per_row * by;
        layout.bytesPerRow = bytes_per_row;
        layout.rowsPerImage = by;
        wgpuQueueWriteTexture(g_wgpu.queue, &dst, src, size, &layout, &extent);
        wt->uploaded = true;
        free(deswizzled);
        return;
    }

    if (fi->kind != FMT_COLOR) {
        free(deswizzled);
        return;
    }

    uint64_t size = (uint64_t)linear_row_bytes * wt->height;
    layout.bytesPerRow = linear_row_bytes;
    wgpuQueueWriteTexture(g_wgpu.queue, &dst, src, (size_t)size, &layout, &extent);
    wt->uploaded = true;
    free(deswizzled);
}

void wgpu_tex_destroy(NvnTexture *tex) {
    if (!tex || !tex->backend) return;
    WgpuTexture *wt = (WgpuTexture *)tex->backend;
    if (wt->depth_sample_view) wgpuTextureViewRelease(wt->depth_sample_view);
    if (wt->view) wgpuTextureViewRelease(wt->view);
    if (wt->texture) wgpuTextureRelease(wt->texture);
    free(wt);
    tex->backend = NULL;
}

static WGPUFilterMode map_filter(uint32_t f) {
    // NVN linear filters are odd (1, 3, 5)
    return (f == 1 || f == 3 || f == 5) ? WGPUFilterMode_Linear : WGPUFilterMode_Nearest;
}

static WGPUMipmapFilterMode map_mip_filter(uint32_t f) {
    return (f >= 4) ? WGPUMipmapFilterMode_Linear : WGPUMipmapFilterMode_Nearest;
}

static WGPUAddressMode map_wrap(uint32_t w) {
    switch (w) {
        case 2: return WGPUAddressMode_Repeat;
        case 3: return WGPUAddressMode_MirrorRepeat;
        default: return WGPUAddressMode_ClampToEdge;
    }
}

WGPUSampler wgpu_sampler_get(const NvnSamplerDesc *s) {
    if (!s || !g_wgpu.device) return NULL;
    if (s->backend) return (WGPUSampler)s->backend;

    WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
    sd.minFilter = map_filter(s->min_filter);
    sd.magFilter = map_filter(s->mag_filter);
    sd.mipmapFilter = map_mip_filter(s->min_filter);
    sd.addressModeU = map_wrap(s->wrap[0]);
    sd.addressModeV = map_wrap(s->wrap[1]);
    sd.addressModeW = map_wrap(s->wrap[2]);
    sd.lodMinClamp = s->lod_min;
    sd.lodMaxClamp = s->lod_max > s->lod_min ? s->lod_max : 32.0f;
    sd.maxAnisotropy = (uint16_t)(s->max_aniso >= 1.0f ? (s->max_aniso > 16.0f ? 16.0f : s->max_aniso) : 1.0f);

    WGPUSampler samp = wgpuDeviceCreateSampler(g_wgpu.device, &sd);
    ((NvnSamplerDesc *)s)->backend = samp;
    return samp;
}

void wgpu_sampler_destroy(NvnSamplerDesc *s) {
    if (!s || !s->backend) return;
    wgpuSamplerRelease((WGPUSampler)s->backend);
    s->backend = NULL;
}

#endif // !MHGU_NULL_BACKEND && __EMSCRIPTEN__
