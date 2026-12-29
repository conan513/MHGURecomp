// Per-frame WebGPU buffer ring for vertex, index, uniform and storage uploads.
#if !defined(MHGU_NULL_BACKEND) && defined(__EMSCRIPTEN__)

#include <stdlib.h>
#include <string.h>

#include "wgpu_internal.h"
#include "../../log.h"

#define RING_DEFAULT_SIZE (16u << 20) // 16 MB per ring

typedef struct BufRing {
    WGPUBuffer buf;
    uint64_t size;
    uint64_t used;
    WGPUBufferUsage usage;
    const char *label;
} BufRing;

static BufRing g_rings[3]; // 0: vertex/index, 1: uniform, 2: storage

static uint64_t align_up(uint64_t v, uint64_t a) {
    if (a <= 1) return v;
    return (v + a - 1) & ~(a - 1);
}

static bool ring_ensure(BufRing *r, uint64_t need) {
    if (!g_wgpu.device) return false;
    if (r->buf && r->size >= need) return true;
    uint64_t new_size = r->size ? r->size * 2 : RING_DEFAULT_SIZE;
    while (new_size < need) new_size *= 2;
    if (r->buf) wgpuBufferRelease(r->buf);

    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.label = (WGPUStringView){.data = r->label, .length = strlen(r->label)};
    bd.usage = r->usage | WGPUBufferUsage_CopyDst;
    bd.size = new_size;
    r->buf = wgpuDeviceCreateBuffer(g_wgpu.device, &bd);
    if (!r->buf) {
        r->size = 0;
        r->used = 0;
        return false;
    }
    r->size = new_size;
    r->used = 0;
    return true;
}

void wgpu_buffers_init(void) {
    g_rings[0].usage = WGPUBufferUsage_Vertex | WGPUBufferUsage_Index;
    g_rings[0].label = "mhgu_vb_ib_ring";
    g_rings[1].usage = WGPUBufferUsage_Uniform;
    g_rings[1].label = "mhgu_ubo_ring";
    g_rings[2].usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc;
    g_rings[2].label = "mhgu_ssbo_ring";

    for (int i = 0; i < 3; i++) {
        ring_ensure(&g_rings[i], i == 0 ? (8u << 20) : (4u << 20));
    }
}

void wgpu_buffers_reset_frame(void) {
    for (int i = 0; i < 3; i++) g_rings[i].used = 0;
}

void wgpu_buffers_shutdown(void) {
    for (int i = 0; i < 3; i++) {
        if (g_rings[i].buf) {
            wgpuBufferRelease(g_rings[i].buf);
            g_rings[i].buf = NULL;
        }
        g_rings[i].size = 0;
        g_rings[i].used = 0;
    }
}

WgpuBufferSlice wgpu_buf_upload(const void *data, uint64_t size, WGPUBufferUsage usage, uint64_t align) {
    WgpuBufferSlice out = {NULL, 0, 0};
    if (!data || !size || !g_wgpu.queue) return out;

    int idx = 0;
    if (usage & WGPUBufferUsage_Uniform) {
        idx = 1;
        if (align < 256) align = 256; // WebGPU minUniformBufferOffsetAlignment
    } else if (usage & WGPUBufferUsage_Storage) {
        idx = 2;
        if (align < 256) align = 256; // WebGPU minStorageBufferOffsetAlignment
    } else {
        if (align < 4) align = 4;
    }

    BufRing *r = &g_rings[idx];
    uint64_t off = align_up(r->used, align);
    uint64_t write_size = align_up(size, 4);
    if (off + write_size > r->size) {
        if (!ring_ensure(r, write_size)) return out;
        off = 0;
    }

    // Pad tail if size wasn't a multiple of 4 (required by wgpuQueueWriteBuffer).
    if (write_size == size) {
        wgpuQueueWriteBuffer(g_wgpu.queue, r->buf, off, data, (size_t)size);
    } else {
        uint8_t *tmp = (uint8_t *)calloc(1, (size_t)write_size);
        if (!tmp) return out;
        memcpy(tmp, data, (size_t)size);
        wgpuQueueWriteBuffer(g_wgpu.queue, r->buf, off, tmp, (size_t)write_size);
        free(tmp);
    }

    r->used = off + write_size;
    out.buffer = r->buf;
    out.offset = off;
    out.size = size;
    return out;
}

#endif // !MHGU_NULL_BACKEND && __EMSCRIPTEN__
