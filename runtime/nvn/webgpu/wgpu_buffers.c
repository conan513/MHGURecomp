// Per-frame CPU-staged WebGPU buffer ring for vertex, index, uniform and storage uploads.
// All writes accumulate into a contiguous CPU staging buffer per ring and are flushed
// with a single wgpuQueueWriteBuffer() call per ring right before wgpuQueueSubmit(),
// eliminating thousands of per-draw Wasm<->JS<->GPU IPC round-trips every frame.
#if !defined(MHGU_NULL_BACKEND) && defined(__EMSCRIPTEN__)

#include <stdlib.h>
#include <string.h>

#include "wgpu_internal.h"
#include "../../log.h"

#define RING_DEFAULT_SIZE (16u << 20) // 16 MB per ring

typedef struct BufRing {
    WGPUBuffer buf;
    uint8_t *cpu;
    uint64_t size;
    uint64_t used;
    uint64_t flushed;
    WGPUBufferUsage usage;
    const char *label;
} BufRing;

static BufRing g_rings[3]; // 0: vertex/index, 1: uniform, 2: storage
static WGPUBuffer g_retired[16];
static int g_nretired;

static uint64_t align_up(uint64_t v, uint64_t a) {
    if (a <= 1) return v;
    return (v + a - 1) & ~(a - 1);
}

static void ring_flush_one(BufRing *r) {
    if (!r->buf || !r->cpu || !g_wgpu.queue) return;
    if (r->used <= r->flushed) return;
    uint64_t bytes = align_up(r->used - r->flushed, 4);
    if (r->flushed + bytes > r->size) bytes = r->size - r->flushed;
    if (bytes > 0) {
        wgpuQueueWriteBuffer(g_wgpu.queue, r->buf, r->flushed, r->cpu + r->flushed, (size_t)bytes);
        r->flushed = r->used;
    }
}

static bool ring_ensure(BufRing *r, uint64_t need) {
    if (!g_wgpu.device) return false;
    if (r->buf && r->cpu && r->size >= need) return true;

    // Flush any pending writes targeting the old buffer before replacing it.
    ring_flush_one(r);

    uint64_t new_size = r->size ? r->size * 2 : RING_DEFAULT_SIZE;
    while (new_size < need) new_size *= 2;

    uint8_t *new_cpu = (uint8_t *)malloc((size_t)new_size);
    if (!new_cpu) return false;

    if (r->buf) {
        // Never release mid-frame while queued draw commands still reference the old buffer.
        if (g_nretired < 16) g_retired[g_nretired++] = r->buf;
        else wgpuBufferRelease(r->buf);
    }
    free(r->cpu);

    WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
    bd.label = (WGPUStringView){.data = r->label, .length = strlen(r->label)};
    bd.usage = r->usage | WGPUBufferUsage_CopyDst;
    bd.size = new_size;
    r->buf = wgpuDeviceCreateBuffer(g_wgpu.device, &bd);
    if (!r->buf) {
        free(new_cpu);
        r->cpu = NULL;
        r->size = 0;
        r->used = 0;
        r->flushed = 0;
        return false;
    }
    r->cpu = new_cpu;
    r->size = new_size;
    r->used = 0;
    r->flushed = 0;
    return true;
}

void wgpu_buffers_init(void) {
    g_rings[0].usage = WGPUBufferUsage_Vertex | WGPUBufferUsage_Index;
    g_rings[0].label = "mhgu_vb_ib_ring";
    g_rings[1].usage = WGPUBufferUsage_Uniform;
    g_rings[1].label = "mhgu_ubo_ring";
    g_rings[2].usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc;
    g_rings[2].label = "mhgu_ssbo_ring";

    ring_ensure(&g_rings[0], 64u << 20);
    ring_ensure(&g_rings[1], 16u << 20);
    ring_ensure(&g_rings[2], 8u << 20);
}

void wgpu_buffers_flush(void) {
    for (int i = 0; i < 3; i++) ring_flush_one(&g_rings[i]);
}

void wgpu_buffers_reset_frame(void) {
    for (int i = 0; i < 3; i++) {
        g_rings[i].used = 0;
        g_rings[i].flushed = 0;
    }
    for (int i = 0; i < g_nretired; i++) wgpuBufferRelease(g_retired[i]);
    g_nretired = 0;
}

void wgpu_buffers_shutdown(void) {
    for (int i = 0; i < 3; i++) {
        if (g_rings[i].buf) {
            wgpuBufferRelease(g_rings[i].buf);
            g_rings[i].buf = NULL;
        }
        free(g_rings[i].cpu);
        g_rings[i].cpu = NULL;
        g_rings[i].size = 0;
        g_rings[i].used = 0;
        g_rings[i].flushed = 0;
    }
}

WgpuBufferSlice wgpu_buf_upload_padded(const void *data, uint64_t copy_size, uint64_t total_size,
                                       WGPUBufferUsage usage, uint64_t align) {
    WgpuBufferSlice out = {NULL, 0, 0};
    if (!data || !total_size || !g_wgpu.queue) return out;
    if (copy_size > total_size) copy_size = total_size;

    int idx = 0;
    if (usage & WGPUBufferUsage_Uniform) {
        idx = 1;
        if (align < 256) align = 256;
    } else if (usage & WGPUBufferUsage_Storage) {
        idx = 2;
        if (align < 256) align = 256;
    } else {
        if (align < 4) align = 4;
    }

    BufRing *r = &g_rings[idx];
    uint64_t off = align_up(r->used, align);
    uint64_t write_size = align_up(total_size, 4);
    if (off + write_size > r->size) {
        if (!ring_ensure(r, write_size)) return out;
        off = 0;
    }

    uint8_t *dst = r->cpu + off;
    if (copy_size > 0) memcpy(dst, data, (size_t)copy_size);
    if (write_size > copy_size) memset(dst + copy_size, 0, (size_t)(write_size - copy_size));

    r->used = off + write_size;
    out.buffer = r->buf;
    out.offset = off;
    out.size = total_size;
    return out;
}

WgpuBufferSlice wgpu_buf_upload(const void *data, uint64_t size, WGPUBufferUsage usage, uint64_t align) {
    return wgpu_buf_upload_padded(data, size, size, usage, align);
}

#endif // !MHGU_NULL_BACKEND && __EMSCRIPTEN__
