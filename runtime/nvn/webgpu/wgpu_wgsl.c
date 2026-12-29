// Direct Maxwell GLSL -> WGSL transpiler for MHGURecomp's WebGPU backend.
//
// Translates the GLSL 460 produced by maxwell_translate(key.glsl = 1) with
// maxwell_no_int64 = true into valid WGSL in-process with zero external deps
// (no shaderc, no SPIRV-Tools, no tint/naga in Wasm).

#if !defined(MHGU_NULL_BACKEND) && defined(__EMSCRIPTEN__)

#include <ctype.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wgpu_internal.h"
#include "../../log.h"

typedef struct WStr {
    char *buf;
    size_t len, cap;
} WStr;

static void ws_reserve(WStr *s, size_t extra) {
    size_t need = s->len + extra + 1;
    if (need <= s->cap) return;
    size_t ncap = s->cap ? s->cap * 2 : 2048;
    while (ncap < need) ncap *= 2;
    char *nb = (char *)realloc(s->buf, ncap);
    if (!nb) return;
    s->buf = nb;
    s->cap = ncap;
}

static void ws_append_n(WStr *s, const char *p, size_t n) {
    if (!n) return;
    ws_reserve(s, n);
    if (!s->buf) return;
    memcpy(s->buf + s->len, p, n);
    s->len += n;
    s->buf[s->len] = '\0';
}

static void ws_append(WStr *s, const char *p) {
    if (p) ws_append_n(s, p, strlen(p));
}

static void wsp(WStr *s, const char *fmt, ...) {
    va_list ap, ap2;
    va_start(ap, fmt);
    va_copy(ap2, ap);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) { va_end(ap2); return; }
    ws_reserve(s, (size_t)n);
    if (!s->buf) { va_end(ap2); return; }
    vsnprintf(s->buf + s->len, (size_t)n + 1, fmt, ap2);
    va_end(ap2);
    s->len += (size_t)n;
}

static char *ws_take(WStr *s) {
    if (!s->buf) return strdup("");
    char *r = s->buf;
    s->buf = NULL;
    s->len = s->cap = 0;
    return r;
}

static void ws_free(WStr *s) {
    free(s->buf);
    s->buf = NULL;
    s->len = s->cap = 0;
}

static bool is_id_start(char c) { return isalpha((unsigned char)c) || c == '_'; }
static bool is_id_char(char c) { return isalnum((unsigned char)c) || c == '_'; }

static bool is_all_digits(const char *p, size_t n) {
    if (!n) return false;
    for (size_t i = 0; i < n; i++)
        if (!isdigit((unsigned char)p[i])) return false;
    return true;
}

static const char *trim_l(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    return p;
}

static const char *wgsl_tex_type(uint8_t t, bool shadow) {
    if (shadow) {
        switch (t) {
            case TEXTYPE_2D_ARRAY:   return "texture_depth_2d_array";
            case TEXTYPE_CUBE:       return "texture_depth_cube";
            case TEXTYPE_CUBE_ARRAY: return "texture_depth_cube_array";
            default:                 return "texture_depth_2d";
        }
    }
    switch (t) {
        case TEXTYPE_1D:         return "texture_1d<f32>";
        case TEXTYPE_3D:         return "texture_3d<f32>";
        case TEXTYPE_CUBE:       return "texture_cube<f32>";
        case TEXTYPE_2D_ARRAY:   return "texture_2d_array<f32>";
        case TEXTYPE_CUBE_ARRAY: return "texture_cube_array<f32>";
        case TEXTYPE_2D_MS:      return "texture_multisampled_2d<f32>";
        default:                 return "texture_2d<f32>";
    }
}

typedef struct ConvCtx {
    const ShaderInfo *info;
    const ShaderKey *key;
    int stage;
    bool in_uniform_flow;
    bool in_switch;
    int branch_depth;
    bool in_hpack;
    uint32_t cbuf_dynamic_used;
    int tmp_seq;
} ConvCtx;

static void convert_expr(ConvCtx *ctx, WStr *out, const char *src, size_t len);

// Find matching ')' for '(' at src[open_pos]. Returns len if unmatched.
static size_t find_matching_paren(const char *src, size_t len, size_t open_pos) {
    int depth = 0;
    for (size_t i = open_pos; i < len; i++) {
        char c = src[i];
        if (c == '(') depth++;
        else if (c == ')') {
            depth--;
            if (depth == 0) return i;
        }
    }
    return len;
}

// Split a comma-separated argument list inside (...) at top paren/bracket level.
static int split_args(const char *src, size_t len, const char *starts[8], size_t lens[8]) {
    int count = 0;
    int pdepth = 0, bdepth = 0;
    size_t cur = 0;
    for (size_t i = 0; i < len; i++) {
        char c = src[i];
        if (c == '(') pdepth++;
        else if (c == ')') pdepth--;
        else if (c == '[') bdepth++;
        else if (c == ']') bdepth--;
        else if (c == ',' && pdepth == 0 && bdepth == 0 && count < 8) {
            starts[count] = src + cur;
            lens[count] = i - cur;
            count++;
            cur = i + 1;
        }
    }
    if (count < 8 && (len > cur || count > 0)) {
        // Trim whitespace
        size_t s = cur, e = len;
        while (s < e && isspace((unsigned char)src[s])) s++;
        while (e > s && isspace((unsigned char)src[e - 1])) e--;
        if (e > s || count > 0) {
            starts[count] = src + s;
            lens[count] = e - s;
            count++;
        }
    }
    return count;
}

// Parse texture slot number from "tN" (trimmed). Returns -1 if not found.
static int parse_tex_slot(const char *p, size_t len) {
    while (len && isspace((unsigned char)*p)) { p++; len--; }
    while (len && isspace((unsigned char)p[len - 1])) len--;
    if (len < 2 || p[0] != 't' || !is_all_digits(p + 1, len - 1)) return -1;
    int slot = 0;
    for (size_t i = 1; i < len; i++) slot = slot * 10 + (p[i] - '0');
    return slot;
}

// Split GLSL vecN(a, b, ...) constructor args if the whole expression is vecN(...).
static int unpack_vec_ctor(const char *p, size_t len, const char *starts[4], size_t lens[4]) {
    while (len && isspace((unsigned char)*p)) { p++; len--; }
    while (len && isspace((unsigned char)p[len - 1])) len--;
    if (len < 6 || strncmp(p, "vec", 3) != 0 || p[4] != '(' || p[len - 1] != ')') return 0;
    if (find_matching_paren(p, len, 4) != len - 1) return 0;
    const char *s8[8]; size_t l8[8];
    int n = split_args(p + 5, len - 6, s8, l8);
    if (n <= 0 || n > 4) return 0;
    for (int i = 0; i < n; i++) { starts[i] = s8[i]; lens[i] = l8[i]; }
    return n;
}

static void emit_tex_call(ConvCtx *ctx, WStr *out, const char *fn, size_t fn_len,
                          const char *args_str, size_t args_len) {
    const char *a[8]; size_t al[8];
    int na = split_args(args_str, args_len, a, al);
    if (na < 2) {
        ws_append_n(out, fn, fn_len);
        ws_append(out, "(");
        convert_expr(ctx, out, args_str, args_len);
        ws_append(out, ")");
        return;
    }
    int slot = parse_tex_slot(a[0], al[0]);
    if (slot < 0 || slot >= ctx->info->ntex) {
        ws_append(out, "vec4<f32>(0.0)");
        return;
    }
    const ShaderTexture *tex = &ctx->info->tex[slot];
    bool is_lod = (fn_len == 10 && !memcmp(fn, "textureLod", 10));
    bool is_fetch = (fn_len == 10 && !memcmp(fn, "texelFetch", 10));
    bool is_query_levels = false;
    (void)is_query_levels;

    if (is_fetch) {
        // texelFetch(tN, coord, lod) -> textureLoad(tN, coord, lod)
        wsp(out, "textureLoad(t%d, ", slot);
        convert_expr(ctx, out, a[1], al[1]);
        ws_append(out, ", ");
        if (na >= 3) convert_expr(ctx, out, a[2], al[2]);
        else ws_append(out, "0");
        ws_append(out, ")");
        return;
    }

    // WGSL requires textureSample / textureSampleBias to be in uniform control flow.
    // Inside switch(pc) or conditional branches we use textureSampleLevel(..., 0.0)
    // so Dawn/Tint uniformity analysis always accepts the shader.
    bool force_level = (ctx->stage != STAGE_FRAGMENT) || ctx->in_switch || (ctx->branch_depth > 0);
    bool has_bias = (!is_lod && na >= 3);

    // Handle array textures where GLSL packs layer in last component of coord vec.
    bool is_array = (tex->type == TEXTYPE_2D_ARRAY || tex->type == TEXTYPE_1D_ARRAY || tex->type == TEXTYPE_CUBE_ARRAY);

    if (tex->shadow) {
        if (is_lod || force_level) wsp(out, "textureSampleCompareLevel(t%d, s%d, ", slot, slot);
        else wsp(out, "textureSampleCompare(t%d, s%d, ", slot, slot);
        const char *cs[4]; size_t cl[4];
        int nc = unpack_vec_ctor(a[1], al[1], cs, cl);
        const char *inner[4]; size_t il[4];
        if (tex->type == TEXTYPE_2D && nc == 3) {
            ws_append(out, "vec2<f32>(");
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, ", ");
            convert_expr(ctx, out, cs[1], cl[1]);
            ws_append(out, "), ");
            convert_expr(ctx, out, cs[2], cl[2]);
        } else if (tex->type == TEXTYPE_2D && nc == 2) {
            // translate.c emits vec3(vec2(u, v), dref) or vec3((vec2(...) + off), dref)
            ws_append(out, "(");
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, "), ");
            convert_expr(ctx, out, cs[1], cl[1]);
        } else if (tex->type == TEXTYPE_2D_ARRAY && nc == 4) {
            ws_append(out, "vec2<f32>(");
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, ", ");
            convert_expr(ctx, out, cs[1], cl[1]);
            ws_append(out, "), u32(");
            convert_expr(ctx, out, cs[2], cl[2]);
            ws_append(out, "), ");
            convert_expr(ctx, out, cs[3], cl[3]);
        } else if (tex->type == TEXTYPE_2D_ARRAY && nc == 3) {
            // translate.c emits vec4(vec2(u, v), float(layer), dref)
            ws_append(out, "(");
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, "), u32(");
            convert_expr(ctx, out, cs[1], cl[1]);
            ws_append(out, "), ");
            convert_expr(ctx, out, cs[2], cl[2]);
        } else if (tex->type == TEXTYPE_CUBE && nc == 4) {
            ws_append(out, "vec3<f32>(");
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, ", ");
            convert_expr(ctx, out, cs[1], cl[1]);
            ws_append(out, ", ");
            convert_expr(ctx, out, cs[2], cl[2]);
            ws_append(out, "), ");
            convert_expr(ctx, out, cs[3], cl[3]);
        } else if (tex->type == TEXTYPE_CUBE && nc == 2) {
            // translate.c emits vec4(vec3(x, y, z), dref)
            ws_append(out, "(");
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, "), ");
            convert_expr(ctx, out, cs[1], cl[1]);
        } else if (tex->type == TEXTYPE_CUBE_ARRAY && nc == 2 && na >= 3 &&
                   unpack_vec_ctor(cs[0], cl[0], inner, il) >= 3) {
            ws_append(out, "(");
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, "), u32(");
            convert_expr(ctx, out, cs[1], cl[1]);
            ws_append(out, "), ");
            convert_expr(ctx, out, a[2], al[2]);
        } else {
            // Fallback: pass coordinates and 0.0 depth ref
            ws_append(out, "vec2<f32>(0.0), 0.0");
        }
        ws_append(out, ")");
        return;
    }

    if (is_lod) wsp(out, "textureSampleLevel(t%d, s%d, ", slot, slot);
    else if (has_bias && !force_level) wsp(out, "textureSampleBias(t%d, s%d, ", slot, slot);
    else if (force_level) wsp(out, "textureSampleLevel(t%d, s%d, ", slot, slot);
    else wsp(out, "textureSample(t%d, s%d, ", slot, slot);

    if (is_array) {
        const char *cs[4]; size_t cl[4];
        int nc = unpack_vec_ctor(a[1], al[1], cs, cl);
        if (tex->type == TEXTYPE_2D_ARRAY && nc == 3) {
            ws_append(out, "vec2<f32>(");
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, ", ");
            convert_expr(ctx, out, cs[1], cl[1]);
            ws_append(out, "), u32(");
            convert_expr(ctx, out, cs[2], cl[2]);
            ws_append(out, ")");
        } else if (tex->type == TEXTYPE_1D_ARRAY && nc == 2) {
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, ", u32(");
            convert_expr(ctx, out, cs[1], cl[1]);
            ws_append(out, ")");
        } else if (tex->type == TEXTYPE_CUBE_ARRAY && nc == 4) {
            ws_append(out, "vec3<f32>(");
            convert_expr(ctx, out, cs[0], cl[0]);
            ws_append(out, ", ");
            convert_expr(ctx, out, cs[1], cl[1]);
            ws_append(out, ", ");
            convert_expr(ctx, out, cs[2], cl[2]);
            ws_append(out, "), u32(");
            convert_expr(ctx, out, cs[3], cl[3]);
            ws_append(out, ")");
        } else {
            convert_expr(ctx, out, a[1], al[1]);
            ws_append(out, ", 0u");
        }
    } else {
        convert_expr(ctx, out, a[1], al[1]);
    }

    if (is_lod && na >= 3) {
        ws_append(out, ", ");
        convert_expr(ctx, out, a[2], al[2]);
    } else if (has_bias && !force_level) {
        ws_append(out, ", ");
        convert_expr(ctx, out, a[2], al[2]);
    } else if (force_level) {
        ws_append(out, ", 0.0");
    }
    ws_append(out, ")");
}

// Recursively convert a GLSL expression to WGSL, handling ternary ?: right-associatively.
static void convert_expr(ConvCtx *ctx, WStr *out, const char *src, size_t len) {
    while (len && isspace((unsigned char)*src)) { src++; len--; }
    while (len && isspace((unsigned char)src[len - 1])) len--;
    if (!len) return;

    // 1. Check for top-level ternary operator: cond ? tval : fval
    int pdepth = 0, bdepth = 0;
    size_t qpos = len;
    for (size_t i = 0; i < len; i++) {
        char c = src[i];
        if (c == '(') pdepth++;
        else if (c == ')') pdepth--;
        else if (c == '[') bdepth++;
        else if (c == ']') bdepth--;
        else if (c == '?' && pdepth == 0 && bdepth == 0) {
            qpos = i;
            break;
        }
    }
    if (qpos < len) {
        // Find matching ':' at top level (counting nested '?')
        int qdepth = 0;
        size_t cpos = len;
        pdepth = bdepth = 0;
        for (size_t i = qpos + 1; i < len; i++) {
            char c = src[i];
            if (c == '(') pdepth++;
            else if (c == ')') pdepth--;
            else if (c == '[') bdepth++;
            else if (c == ']') bdepth--;
            else if (pdepth == 0 && bdepth == 0) {
                if (c == '?') qdepth++;
                else if (c == ':') {
                    if (qdepth == 0) { cpos = i; break; }
                    qdepth--;
                }
            }
        }
        if (cpos < len) {
            ws_append(out, "select(");
            convert_expr(ctx, out, src + cpos + 1, len - cpos - 1);
            ws_append(out, ", ");
            convert_expr(ctx, out, src + qpos + 1, cpos - qpos - 1);
            ws_append(out, ", ");
            convert_expr(ctx, out, src, qpos);
            ws_append(out, ")");
            return;
        }
    }

    // 2. Scan tokens / sub-expressions / calls
    size_t i = 0;
    while (i < len) {
        char c = src[i];
        // Strip inline comments inside expressions
        if (i + 1 < len && c == '/' && src[i + 1] == '*') {
            size_t j = i + 2;
            while (j + 1 < len && !(src[j] == '*' && src[j + 1] == '/')) j++;
            i = (j + 1 < len) ? j + 2 : len;
            continue;
        }
        // Parenthesized sub-expression (may contain ternary!)
        if (c == '(') {
            size_t close = find_matching_paren(src, len, i);
            ws_append(out, "(");
            convert_expr(ctx, out, src + i + 1, close > i + 1 ? close - i - 1 : 0);
            ws_append(out, ")");
            i = close < len ? close + 1 : len;
            continue;
        }
        // Bracketed index expression
        if (c == '[') {
            int bd = 0;
            size_t close = len;
            for (size_t j = i; j < len; j++) {
                if (src[j] == '[') bd++;
                else if (src[j] == ']') {
                    bd--;
                    if (bd == 0) { close = j; break; }
                }
            }
            ws_append(out, "[");
            convert_expr(ctx, out, src + i + 1, close > i + 1 ? close - i - 1 : 0);
            ws_append(out, "]");
            i = close < len ? close + 1 : len;
            continue;
        }
        // Numbers (keep hex/float/u/f suffixes intact)
        if (isdigit((unsigned char)c)) {
            size_t st = i;
            if (c == '0' && i + 1 < len && (src[i + 1] == 'x' || src[i + 1] == 'X')) {
                i += 2;
                while (i < len && isxdigit((unsigned char)src[i])) i++;
                if (i < len && (src[i] == 'u' || src[i] == 'U')) i++;
            } else {
                while (i < len && (isdigit((unsigned char)src[i]) || src[i] == '.')) i++;
                if (i < len && (src[i] == 'e' || src[i] == 'E')) {
                    i++;
                    if (i < len && (src[i] == '+' || src[i] == '-')) i++;
                    while (i < len && isdigit((unsigned char)src[i])) i++;
                }
                if (i < len && (src[i] == 'f' || src[i] == 'F' || src[i] == 'u' || src[i] == 'U')) i++;
            }
            ws_append_n(out, src + st, i - st);
            continue;
        }
        // Identifiers and function calls
        if (is_id_start(c)) {
            size_t st = i;
            while (i < len && is_id_char(src[i])) i++;
            size_t idlen = i - st;
            const char *id = src + st;
            bool after_dot = (st > 0 && src[st - 1] == '.');
            // Check if followed by '(' (skipping spaces)
            size_t k = i;
            while (k < len && (src[k] == ' ' || src[k] == '\t')) k++;
            bool is_call = (!after_dot && k < len && src[k] == '(');

            if (after_dot) {
                ws_append_n(out, id, idlen);
                continue;
            }

            if (is_call) {
                size_t close = find_matching_paren(src, len, k);
                const char *arg_s = src + k + 1;
                size_t arg_l = close > k + 1 ? close - k - 1 : 0;

                if ((idlen == 7 && !memcmp(id, "texture", 7)) ||
                    (idlen == 10 && !memcmp(id, "textureLod", 10)) ||
                    (idlen == 10 && !memcmp(id, "texelFetch", 10))) {
                    emit_tex_call(ctx, out, id, idlen, arg_s, arg_l);
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if (idlen == 18 && !memcmp(id, "textureQueryLevels", 18)) {
                    int slot = parse_tex_slot(arg_s, arg_l);
                    if (slot >= 0) wsp(out, "i32(textureNumLevels(t%d))", slot);
                    else ws_append(out, "1");
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if (idlen == 5 && !memcmp(id, "isnan", 5)) {
                    ws_append(out, "((");
                    convert_expr(ctx, out, arg_s, arg_l);
                    ws_append(out, ") != (");
                    convert_expr(ctx, out, arg_s, arg_l);
                    ws_append(out, "))");
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if (idlen == 4 && !memcmp(id, "as_u", 4)) {
                    ws_append(out, "bitcast<u32>(");
                    convert_expr(ctx, out, arg_s, arg_l);
                    ws_append(out, ")");
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if (idlen == 4 && !memcmp(id, "as_f", 4)) {
                    ws_append(out, "bitcast<f32>(");
                    convert_expr(ctx, out, arg_s, arg_l);
                    ws_append(out, ")");
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if (idlen == 4 && !memcmp(id, "as_i", 4)) {
                    ws_append(out, "bitcast<i32>(");
                    convert_expr(ctx, out, arg_s, arg_l);
                    ws_append(out, ")");
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if ((idlen == 3 && !memcmp(id, "sx8", 3)) || (idlen == 4 && !memcmp(id, "sx16", 4))) {
                    wsp(out, "%.*s_i(bitcast<i32>(", (int)idlen, id);
                    convert_expr(ctx, out, arg_s, arg_l);
                    ws_append(out, "))");
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if (idlen == 3 && !memcmp(id, "cbr", 3)) {
                    const char *a[8]; size_t al[8];
                    int na = split_args(arg_s, arg_l, a, al);
                    if (na == 2 && al[0] >= 3 && !memcmp(a[0], "cb", 2) && is_all_digits(a[0] + 2, al[0] - 2)) {
                        int cb_idx = atoi(a[0] + 2);
                        if (cb_idx >= 0 && cb_idx < 18) ctx->cbuf_dynamic_used |= 1u << cb_idx;
                        wsp(out, "cbr_%d(", cb_idx);
                        convert_expr(ctx, out, a[1], al[1]);
                        ws_append(out, ")");
                        i = close < len ? close + 1 : len;
                        continue;
                    }
                }
                if (idlen == 5 && !memcmp(id, "mulhi", 5)) {
                    const char *tr = arg_s;
                    size_t tl = arg_l;
                    while (tl && isspace((unsigned char)*tr)) { tr++; tl--; }
                    bool is_signed = (tl >= 4 && !memcmp(tr, "int(", 4)) || (tl >= 4 && !memcmp(tr, "i32(", 4));
                    ws_append(out, is_signed ? "mulhi_i(" : "mulhi_u(");
                    convert_expr(ctx, out, arg_s, arg_l);
                    ws_append(out, ")");
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if (idlen == 5 && !memcmp(id, "hpack", 5)) {
                    bool prev = ctx->in_hpack;
                    ctx->in_hpack = true;
                    ws_append(out, "hpack(");
                    convert_expr(ctx, out, arg_s, arg_l);
                    ws_append(out, ")");
                    ctx->in_hpack = prev;
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if (idlen == 8 && !memcmp(id, "saturate", 8)) {
                    ws_append(out, ctx->in_hpack ? "saturate_v2(" : "saturate_f(");
                    convert_expr(ctx, out, arg_s, arg_l);
                    ws_append(out, ")");
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if (idlen == 18 && !memcmp(id, "subgroupShuffleXor", 18)) {
                    // WebGPU doesn't have subgroupShuffleXor in base spec without extension; return lane value
                    const char *a[8]; size_t al[8];
                    int na = split_args(arg_s, arg_l, a, al);
                    if (na >= 1) convert_expr(ctx, out, a[0], al[0]);
                    else ws_append(out, "0u");
                    i = close < len ? close + 1 : len;
                    continue;
                }
                if ((idlen == 15 && !memcmp(id, "subgroupShuffle", 15)) ||
                    (idlen == 17 && !memcmp(id, "subgroupShuffleUp", 17)) ||
                    (idlen == 19 && !memcmp(id, "subgroupShuffleDown", 19))) {
                    const char *a[8]; size_t al[8];
                    int na = split_args(arg_s, arg_l, a, al);
                    if (na >= 1) convert_expr(ctx, out, a[0], al[0]);
                    else ws_append(out, "0u");
                    i = close < len ? close + 1 : len;
                    continue;
                }

                // Simple function name remaps
                if (idlen == 4 && !memcmp(id, "uint", 4)) ws_append(out, "u32");
                else if (idlen == 3 && !memcmp(id, "int", 3)) ws_append(out, "i32");
                else if (idlen == 5 && !memcmp(id, "float", 5)) ws_append(out, "f32");
                else if (idlen == 4 && !memcmp(id, "vec2", 4)) ws_append(out, "vec2<f32>");
                else if (idlen == 4 && !memcmp(id, "vec3", 4)) ws_append(out, "vec3<f32>");
                else if (idlen == 4 && !memcmp(id, "vec4", 4)) ws_append(out, "vec4<f32>");
                else if (idlen == 5 && !memcmp(id, "ivec2", 5)) ws_append(out, "vec2<i32>");
                else if (idlen == 5 && !memcmp(id, "ivec3", 5)) ws_append(out, "vec3<i32>");
                else if (idlen == 5 && !memcmp(id, "ivec4", 5)) ws_append(out, "vec4<i32>");
                else if (idlen == 5 && !memcmp(id, "uvec2", 5)) ws_append(out, "vec2<u32>");
                else if (idlen == 5 && !memcmp(id, "uvec3", 5)) ws_append(out, "vec3<u32>");
                else if (idlen == 5 && !memcmp(id, "uvec4", 5)) ws_append(out, "vec4<u32>");
                else if (idlen == 5 && !memcmp(id, "bvec2", 5)) ws_append(out, "vec2<bool>");
                else if (idlen == 5 && !memcmp(id, "bvec3", 5)) ws_append(out, "vec3<bool>");
                else if (idlen == 5 && !memcmp(id, "bvec4", 5)) ws_append(out, "vec4<bool>");
                else if (idlen == 15 && !memcmp(id, "uintBitsToFloat", 15)) ws_append(out, "bitcast<f32>");
                else if (idlen == 15 && !memcmp(id, "floatBitsToUint", 15)) ws_append(out, "bitcast<u32>");
                else if (idlen == 14 && !memcmp(id, "intBitsToFloat", 14)) ws_append(out, "bitcast<f32>");
                else if (idlen == 14 && !memcmp(id, "floatBitsToInt", 14)) ws_append(out, "bitcast<i32>");
                else if (idlen == 11 && !memcmp(id, "inversesqrt", 11)) ws_append(out, "inverseSqrt");
                else if (idlen == 9 && !memcmp(id, "roundEven", 9)) ws_append(out, "round");
                else if (idlen == 12 && !memcmp(id, "packHalf2x16", 12)) ws_append(out, "pack2x16float");
                else if (idlen == 14 && !memcmp(id, "unpackHalf2x16", 14)) ws_append(out, "unpack2x16float");
                else if (idlen == 3 && !memcmp(id, "clz", 3)) ws_append(out, "clz_u");
                else if (idlen == 8 && !memcmp(id, "popcount", 8)) ws_append(out, "popcount_u");
                else if (idlen == 3 && !memcmp(id, "bfi", 3)) ws_append(out, "bfi_u");
                else if (idlen == 4 && !memcmp(id, "fmin", 4)) ws_append(out, "fmin_f");
                else if (idlen == 4 && !memcmp(id, "fmax", 4)) ws_append(out, "fmax_f");
                else if (idlen == 4 && !memcmp(id, "dFdx", 4)) ws_append(out, "dpdx");
                else if (idlen == 4 && !memcmp(id, "dFdy", 4)) ws_append(out, "dpdy");
                else ws_append_n(out, id, idlen);

                ws_append(out, "(");
                convert_expr(ctx, out, arg_s, arg_l);
                ws_append(out, ")");
                i = close < len ? close + 1 : len;
                continue;
            }

            // Non-call identifiers
            if (idlen == 11 && !memcmp(id, "gl_Position", 11)) ws_append(out, "out.pos");
            else if (idlen == 12 && !memcmp(id, "gl_FragCoord", 12)) ws_append(out, "in.pos");
            else if (idlen == 12 && !memcmp(id, "gl_FragDepth", 12)) ws_append(out, "out.depth");
            else if (idlen == 14 && !memcmp(id, "gl_FrontFacing", 14)) ws_append(out, "front_facing");
            else if (idlen == 13 && !memcmp(id, "gl_PointCoord", 13)) ws_append(out, "vec2<f32>(0.5, 0.5)");
            else if (idlen == 12 && !memcmp(id, "gl_PointSize", 12)) ws_append(out, "_psize");
            else if (idlen == 14 && !memcmp(id, "gl_VertexIndex", 14)) ws_append(out, "i32(vid)");
            else if (idlen == 16 && !memcmp(id, "gl_InstanceIndex", 16)) ws_append(out, "i32(iid)");
            else if (idlen == 20 && !memcmp(id, "gl_LocalInvocationID", 20)) ws_append(out, "tid");
            else if (idlen == 14 && !memcmp(id, "gl_WorkGroupID", 14)) ws_append(out, "ctaid");
            else if (idlen == 23 && !memcmp(id, "gl_SubgroupInvocationID", 23)) ws_append(out, "0u");
            else if (idlen == 4 && !memcmp(id, "uint", 4)) ws_append(out, "u32");
            else if (idlen == 3 && !memcmp(id, "int", 3)) ws_append(out, "i32");
            else if (idlen == 5 && !memcmp(id, "float", 5)) ws_append(out, "f32");
            else if (id[0] == 'a' && idlen > 1 && is_all_digits(id + 1, idlen - 1) && ctx->stage == STAGE_VERTEX) {
                wsp(out, "in.%.*s", (int)idlen, id);
            } else if (id[0] == 'v' && idlen > 1 && is_all_digits(id + 1, idlen - 1)) {
                if (ctx->stage == STAGE_VERTEX) wsp(out, "out.%.*s", (int)idlen, id);
                else wsp(out, "in.%.*s", (int)idlen, id);
            } else if (id[0] == 'c' && idlen > 1 && is_all_digits(id + 1, idlen - 1) && ctx->stage == STAGE_FRAGMENT) {
                wsp(out, "out.%.*s", (int)idlen, id);
            } else {
                ws_append_n(out, id, idlen);
            }
            continue;
        }
        // Any other character
        ws_append_n(out, &c, 1);
        i++;
    }
}

static const char *glsl_type_to_wgsl(const char *t) {
    if (!strcmp(t, "uint")) return "u32";
    if (!strcmp(t, "int")) return "i32";
    if (!strcmp(t, "float")) return "f32";
    if (!strcmp(t, "bool")) return "bool";
    if (!strcmp(t, "vec2")) return "vec2<f32>";
    if (!strcmp(t, "vec3")) return "vec3<f32>";
    if (!strcmp(t, "vec4")) return "vec4<f32>";
    if (!strcmp(t, "ivec2")) return "vec2<i32>";
    if (!strcmp(t, "ivec3")) return "vec3<i32>";
    if (!strcmp(t, "ivec4")) return "vec4<i32>";
    if (!strcmp(t, "uvec2")) return "vec2<u32>";
    if (!strcmp(t, "uvec3")) return "vec3<u32>";
    if (!strcmp(t, "uvec4")) return "vec4<u32>";
    return NULL;
}

// Convert a single GLSL statement (without trailing semicolon) inside main().
static void emit_single_stmt(ConvCtx *ctx, WStr *out, const char *raw, size_t len) {
    while (len && isspace((unsigned char)*raw)) { raw++; len--; }
    while (len && isspace((unsigned char)raw[len - 1])) len--;
    if (!len) return;

    // Strip leading comments
    if (len >= 2 && raw[0] == '/' && raw[1] == '/') return;
    if (len >= 2 && raw[0] == '/' && raw[1] == '*') {
        if (raw[len - 2] == '*' && raw[len - 1] == '/') return;
    }

    // Handle discard;
    if (len == 7 && !memcmp(raw, "discard", 7)) {
        if (ctx->stage == STAGE_FRAGMENT) ws_append(out, "discard;\n");
        return;
    }
    if ((len == 5 && !memcmp(raw, "break", 5)) || (len == 8 && !memcmp(raw, "continue", 8))) {
        ws_append_n(out, raw, len);
        ws_append(out, ";\n");
        return;
    }
    // Skip GLSL local array zero-init loop right after "uint lmem[N]"
    if (len > 15 && !memcmp(raw, "for (int li_ = ", 15)) return;

    // Handle special uaddCarry statements:
    //   uint sum = uaddCarry(a, b, k1)
    //   sum = uaddCarry(sum, b, k2)
    const char *uc = NULL;
    for (size_t i = 0; i + 10 <= len; i++) {
        if (!memcmp(raw + i, "uaddCarry(", 10)) { uc = raw + i; break; }
    }
    if (uc) {
        size_t uc_open = (size_t)(uc - raw) + 9;
        size_t uc_close = find_matching_paren(raw, len, uc_open);
        const char *uargs[8]; size_t ual[8];
        int nua = split_args(raw + uc_open + 1, uc_close - uc_open - 1, uargs, ual);
        if (nua == 3) {
            // Determine LHS (either "uint a, b = ..." or "uint lhs = ..." or "lhs = ...")
            const char *eq = memchr(raw, '=', (size_t)(uc - raw));
            if (eq) {
                const char *lhs_s = raw;
                size_t lhs_l = (size_t)(eq - raw);
                while (lhs_l && isspace((unsigned char)lhs_s[lhs_l - 1])) lhs_l--;
                bool is_decl = (lhs_l > 5 && !memcmp(lhs_s, "uint ", 5));
                if (is_decl) { lhs_s += 5; lhs_l -= 5; }
                // Handle "uint gaC, gaL = uaddCarry(...)"
                if (is_decl) {
                    const char *comma = memchr(lhs_s, ',', lhs_l);
                    if (comma) {
                        const char *prev_name = lhs_s;
                        size_t prev_len = (size_t)(comma - lhs_s);
                        while (prev_len && isspace((unsigned char)prev_name[prev_len - 1])) prev_len--;
                        wsp(out, "var %.*s: u32;\n", (int)prev_len, prev_name);
                        lhs_s = comma + 1;
                        lhs_l = (size_t)(eq - lhs_s);
                        while (lhs_l && isspace((unsigned char)*lhs_s)) { lhs_s++; lhs_l--; }
                        while (lhs_l && isspace((unsigned char)lhs_s[lhs_l - 1])) lhs_l--;
                    }
                }
                int tmp = ctx->tmp_seq++;
                wsp(out, "let _uc%d = uadd_carry(", tmp);
                convert_expr(ctx, out, uargs[0], ual[0]);
                ws_append(out, ", ");
                convert_expr(ctx, out, uargs[1], ual[1]);
                ws_append(out, ");\n");
                wsp(out, "%.*s = _uc%d.y;\n", (int)ual[2], uargs[2], tmp);
                if (is_decl) wsp(out, "var %.*s: u32 = _uc%d.x;\n", (int)lhs_l, lhs_s, tmp);
                else wsp(out, "%.*s = _uc%d.x;\n", (int)lhs_l, lhs_s, tmp);
                return;
            }
        }
    }

    // Handle ssy[ssy_n++] = X; / pbk[pbk_n++] = X; / pcnt[pcnt_n++] = X;
    if ((len > 12 && !memcmp(raw, "ssy[ssy_n++]", 12)) ||
        (len > 12 && !memcmp(raw, "pbk[pbk_n++]", 12)) ||
        (len > 14 && !memcmp(raw, "pcnt[pcnt_n++]", 14))) {
        const char *arr = raw[0] == 's' ? "ssy" : (raw[1] == 'b' ? "pbk" : "pcnt");
        const char *eq = memchr(raw, '=', len);
        if (eq) {
            wsp(out, "%s[%s_n] = ", arr, arr);
            convert_expr(ctx, out, eq + 1, len - (size_t)(eq + 1 - raw));
            wsp(out, "; %s_n = %s_n + 1u;\n", arr, arr);
            return;
        }
    }
    // Handle pc = ssy[--ssy_n] / pbk[--pbk_n]
    if (len > 15 && !memcmp(raw, "pc = ssy[--ssy_n]", 17)) {
        ws_append(out, "ssy_n = ssy_n - 1u; pc = ssy[ssy_n];\n");
        return;
    }
    if (len > 15 && !memcmp(raw, "pc = pbk[--pbk_n]", 17)) {
        ws_append(out, "pbk_n = pbk_n - 1u; pc = pbk[pbk_n];\n");
        return;
    }
    // Handle prod <<= 16
    if (len >= 11 && !memcmp(raw, "prod <<= 16", 11)) {
        ws_append(out, "prod = prod << 16u;\n");
        return;
    }
    // Handle `ltint` swizzle assignment (`c0.rgb = ...`)
    if (len >= 6 && (!memcmp(raw, "c0.rgb", 6) || !memcmp(raw, "out.c0.rgb", 10))) {
        const char *eq = memchr(raw, '=', len);
        if (eq) {
            int tmp = ctx->tmp_seq++;
            wsp(out, "let _rgb%d = ", tmp);
            convert_expr(ctx, out, eq + 1, len - (size_t)(eq + 1 - raw));
            wsp(out, "; out.c0 = vec4<f32>(_rgb%d.x, _rgb%d.y, _rgb%d.z, out.c0.w);\n", tmp, tmp, tmp);
            return;
        }
    }
    // Handle atomicAnd / atomicOr on gmem_.w[wi] (not yet wired for compute/storage)
    if ((len > 10 && !memcmp(raw, "atomicAnd(", 10)) || (len > 9 && !memcmp(raw, "atomicOr(", 9))) {
        return;
    }

    // Handle typed variable declaration: "<type> <decl1>, <decl2>, ..."
    size_t sp_pos = 0;
    while (sp_pos < len && is_id_char(raw[sp_pos])) sp_pos++;
    if (sp_pos > 0 && sp_pos < len && raw[sp_pos] == ' ') {
        char tbuf[32];
        if (sp_pos < sizeof(tbuf)) {
            memcpy(tbuf, raw, sp_pos);
            tbuf[sp_pos] = '\0';
            const char *wtype = glsl_type_to_wgsl(tbuf);
            if (wtype) {
                const char *rest = raw + sp_pos + 1;
                size_t rlen = len - sp_pos - 1;
                // Split declarations on top-level commas
                const char *dparts[8]; size_t dlen[8];
                int nd = split_args(rest, rlen, dparts, dlen);
                for (int d = 0; d < nd; d++) {
                    const char *dp = dparts[d];
                    size_t dl = dlen[d];
                    while (dl && isspace((unsigned char)*dp)) { dp++; dl--; }
                    while (dl && isspace((unsigned char)dp[dl - 1])) dl--;
                    if (!dl) continue;
                    // Check array declaration e.g. lmem[64]
                    const char *lb = memchr(dp, '[', dl);
                    const char *eq = memchr(dp, '=', dl);
                    if (lb && (!eq || lb < eq)) {
                        const char *rb = memchr(lb, ']', dl - (size_t)(lb - dp));
                        if (rb) {
                            wsp(out, "var %.*s: array<%s, %.*s>;\n",
                                (int)(lb - dp), dp, wtype, (int)(rb - lb - 1), lb + 1);
                            continue;
                        }
                    }
                    if (eq) {
                        const char *name = dp;
                        size_t nlen = (size_t)(eq - dp);
                        while (nlen && isspace((unsigned char)name[nlen - 1])) nlen--;
                        wsp(out, "var %.*s: %s = ", (int)nlen, name, wtype);
                        convert_expr(ctx, out, eq + 1, dl - (size_t)(eq + 1 - dp));
                        ws_append(out, ";\n");
                    } else {
                        wsp(out, "var %.*s: %s;\n", (int)dl, dp, wtype);
                    }
                }
                return;
            }
        }
    }

    // Generic statement (assignment, etc.)
    convert_expr(ctx, out, raw, len);
    ws_append(out, ";\n");
}

typedef struct CaseBlock {
    uint32_t pc;
    bool is_default;
    char *body;
    size_t body_len;
    bool ends_with_jump;
} CaseBlock;

static bool block_ends_with_jump(const char *s, size_t len) {
    while (len > 0 && isspace((unsigned char)s[len - 1])) len--;
    if (len >= 9 && !memcmp(s + len - 9, "continue;", 9)) return true;
    if (len >= 6 && !memcmp(s + len - 6, "break;", 6)) return true;
    return false;
}

// Convert a stream of GLSL statements (inside `void main() { ... }`) to WGSL.
static void convert_block(ConvCtx *ctx, WStr *out, const char *src, size_t len) {
    size_t i = 0;
    while (i < len) {
        while (i < len && isspace((unsigned char)src[i])) i++;
        if (i >= len) break;

        // Line comment
        if (i + 1 < len && src[i] == '/' && src[i + 1] == '/') {
            while (i < len && src[i] != '\n') i++;
            continue;
        }
        // Block comment
        if (i + 1 < len && src[i] == '/' && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < len && !(src[i] == '*' && src[i + 1] == '/')) i++;
            i = (i + 1 < len) ? i + 2 : len;
            continue;
        }
        // Standalone block { ... }
        if (src[i] == '{') {
            int d = 0;
            size_t j = i;
            while (j < len) {
                if (src[j] == '{') d++;
                else if (src[j] == '}') { d--; if (d == 0) break; }
                j++;
            }
            ws_append(out, "{\n");
            convert_block(ctx, out, src + i + 1, j > i + 1 ? j - i - 1 : 0);
            ws_append(out, "}\n");
            i = j < len ? j + 1 : len;
            continue;
        }
        // do { ... } while (false);
        if (i + 2 <= len && !memcmp(src + i, "do", 2) && (i + 2 == len || !is_id_char(src[i + 2]))) {
            size_t j = i + 2;
            while (j < len && isspace((unsigned char)src[j])) j++;
            if (j < len && src[j] == '{') {
                int d = 0;
                size_t close = j;
                while (close < len) {
                    if (src[close] == '{') d++;
                    else if (src[close] == '}') { d--; if (d == 0) break; }
                    close++;
                }
                ws_append(out, "loop {\n");
                convert_block(ctx, out, src + j + 1, close > j + 1 ? close - j - 1 : 0);
                ws_append(out, "break;\n}\n");
                // Skip "while (false);"
                size_t after = close < len ? close + 1 : len;
                while (after < len && src[after] != ';') after++;
                i = after < len ? after + 1 : len;
                continue;
            }
        }
        // for (uint guard = 0u; guard < 100000u; guard++) { ... }
        if (i + 4 <= len && !memcmp(src + i, "for", 3) && !is_id_char(src[i + 3])) {
            size_t lp = i + 3;
            while (lp < len && isspace((unsigned char)src[lp])) lp++;
            if (lp < len && src[lp] == '(') {
                size_t rp = find_matching_paren(src, len, lp);
                size_t bstart = rp < len ? rp + 1 : len;
                while (bstart < len && isspace((unsigned char)src[bstart])) bstart++;
                if (bstart < len && src[bstart] == '{') {
                    int d = 0;
                    size_t bclose = bstart;
                    while (bclose < len) {
                        if (src[bclose] == '{') d++;
                        else if (src[bclose] == '}') { d--; if (d == 0) break; }
                        bclose++;
                    }
                    // Skip lmem zero-init loop
                    if (strstr(src + lp, "li_") && (size_t)(strstr(src + lp, "li_") - (src + lp)) < (rp - lp)) {
                        i = bclose < len ? bclose + 1 : len;
                        continue;
                    }
                    ws_append(out, "for (var guard: u32 = 0u; guard < 100000u; guard = guard + 1u) {\n");
                    convert_block(ctx, out, src + bstart + 1, bclose > bstart + 1 ? bclose - bstart - 1 : 0);
                    ws_append(out, "}\n");
                    i = bclose < len ? bclose + 1 : len;
                    continue;
                }
                // Single-statement for (lmem init) -> skip
                size_t semi = rp;
                while (semi < len && src[semi] != ';') semi++;
                i = semi < len ? semi + 1 : len;
                continue;
            }
        }
        // switch (pc) { case Nu: ... default: ... }
        if (i + 7 <= len && !memcmp(src + i, "switch", 6) && !is_id_char(src[i + 6])) {
            size_t lp = i + 6;
            while (lp < len && isspace((unsigned char)src[lp])) lp++;
            size_t rp = (lp < len && src[lp] == '(') ? find_matching_paren(src, len, lp) : len;
            size_t bstart = rp < len ? rp + 1 : len;
            while (bstart < len && isspace((unsigned char)src[bstart])) bstart++;
            if (bstart < len && src[bstart] == '{') {
                int d = 0;
                size_t bclose = bstart;
                while (bclose < len) {
                    if (src[bclose] == '{') d++;
                    else if (src[bclose] == '}') { d--; if (d == 0) break; }
                    bclose++;
                }
                const char *sw = src + bstart + 1;
                size_t sw_len = bclose > bstart + 1 ? bclose - bstart - 1 : 0;
                // Parse case blocks
                CaseBlock *cases = NULL;
                size_t ncases = 0, ccap = 0;
                size_t p = 0;
                while (p < sw_len) {
                    while (p < sw_len && isspace((unsigned char)sw[p])) p++;
                    if (p >= sw_len) break;
                    bool is_def = false;
                    uint32_t pc = 0;
                    if (p + 5 <= sw_len && !memcmp(sw + p, "case ", 5)) {
                        size_t q = p + 5;
                        pc = (uint32_t)strtoul(sw + q, NULL, 10);
                        while (q < sw_len && sw[q] != ':') q++;
                        p = q < sw_len ? q + 1 : sw_len;
                    } else if (p + 8 <= sw_len && !memcmp(sw + p, "default:", 8)) {
                        is_def = true;
                        p += 8;
                    } else {
                        p++;
                        continue;
                    }
                    // Scan until next top-level "case " or "default:"
                    size_t cs = p;
                    int bdepth = 0;
                    while (p < sw_len) {
                        if (sw[p] == '{') bdepth++;
                        else if (sw[p] == '}') { if (bdepth > 0) bdepth--; }
                        else if (bdepth == 0) {
                            if (p + 5 <= sw_len && !memcmp(sw + p, "case ", 5)) break;
                            if (p + 8 <= sw_len && !memcmp(sw + p, "default:", 8)) break;
                        }
                        p++;
                    }
                    if (ncases == ccap) {
                        ccap = ccap ? ccap * 2 : 64;
                        cases = (CaseBlock *)realloc(cases, ccap * sizeof(*cases));
                    }
                    cases[ncases].pc = pc;
                    cases[ncases].is_default = is_def;
                    cases[ncases].body = (char *)malloc(p - cs + 1);
                    memcpy(cases[ncases].body, sw + cs, p - cs);
                    cases[ncases].body[p - cs] = '\0';
                    cases[ncases].body_len = p - cs;
                    cases[ncases].ends_with_jump = false;
                    ncases++;
                }

                bool prev_sw = ctx->in_switch;
                ctx->in_switch = true;
                ws_append(out, "switch (pc) {\n");
                for (size_t ci = 0; ci < ncases; ci++) {
                    if (cases[ci].is_default) ws_append(out, "  default: {\n");
                    else wsp(out, "  case %uu: {\n", cases[ci].pc);
                    WStr cb = {0};
                    convert_block(ctx, &cb, cases[ci].body, cases[ci].body_len);
                    if (cb.buf) ws_append_n(out, cb.buf, cb.len);
                    bool jumps = cb.buf && block_ends_with_jump(cb.buf, cb.len);
                    if (!jumps && !cases[ci].is_default && ci + 1 < ncases && !cases[ci + 1].is_default) {
                        wsp(out, "    pc = %uu;\n", cases[ci + 1].pc);
                    } else if (!jumps && !cases[ci].is_default) {
                        ws_append(out, "    exit_now = true;\n");
                    }
                    ws_free(&cb);
                    ws_append(out, "  }\n");
                    free(cases[ci].body);
                }
                free(cases);
                ws_append(out, "}\n");
                ctx->in_switch = prev_sw;
                i = bclose < len ? bclose + 1 : len;
                continue;
            }
        }
        // if (...) { ... } / if (...) stmt;
        if (i + 2 <= len && !memcmp(src + i, "if", 2) && !is_id_char(src[i + 2])) {
            size_t lp = i + 2;
            while (lp < len && isspace((unsigned char)src[lp])) lp++;
            if (lp < len && src[lp] == '(') {
                size_t rp = find_matching_paren(src, len, lp);
                ws_append(out, "if (");
                convert_expr(ctx, out, src + lp + 1, rp > lp + 1 ? rp - lp - 1 : 0);
                ws_append(out, ") {\n");
                size_t body_s = rp < len ? rp + 1 : len;
                while (body_s < len && isspace((unsigned char)src[body_s])) body_s++;
                ctx->branch_depth++;
                if (body_s < len && src[body_s] == '{') {
                    int d = 0;
                    size_t bclose = body_s;
                    while (bclose < len) {
                        if (src[bclose] == '{') d++;
                        else if (src[bclose] == '}') { d--; if (d == 0) break; }
                        bclose++;
                    }
                    convert_block(ctx, out, src + body_s + 1, bclose > body_s + 1 ? bclose - body_s - 1 : 0);
                    i = bclose < len ? bclose + 1 : len;
                } else {
                    size_t semi = body_s;
                    while (semi < len && src[semi] != ';') semi++;
                    emit_single_stmt(ctx, out, src + body_s, semi - body_s);
                    i = semi < len ? semi + 1 : len;
                }
                ctx->branch_depth--;
                ws_append(out, "}\n");
                // Check optional else
                size_t es = i;
                while (es < len && isspace((unsigned char)src[es])) es++;
                if (es + 4 <= len && !memcmp(src + es, "else", 4) && !is_id_char(src[es + 4])) {
                    size_t eb = es + 4;
                    while (eb < len && isspace((unsigned char)src[eb])) eb++;
                    ws_append(out, "else {\n");
                    ctx->branch_depth++;
                    if (eb < len && src[eb] == '{') {
                        int d = 0;
                        size_t bclose = eb;
                        while (bclose < len) {
                            if (src[bclose] == '{') d++;
                            else if (src[bclose] == '}') { d--; if (d == 0) break; }
                            bclose++;
                        }
                        convert_block(ctx, out, src + eb + 1, bclose > eb + 1 ? bclose - eb - 1 : 0);
                        i = bclose < len ? bclose + 1 : len;
                    } else {
                        size_t semi = eb;
                        while (semi < len && src[semi] != ';') semi++;
                        emit_single_stmt(ctx, out, src + eb, semi - eb);
                        i = semi < len ? semi + 1 : len;
                    }
                    ctx->branch_depth--;
                    ws_append(out, "}\n");
                }
                continue;
            }
        }
        // Regular statement up to next ';'
        size_t semi = i;
        int pd = 0;
        while (semi < len) {
            if (src[semi] == '(') pd++;
            else if (src[semi] == ')') pd--;
            else if (src[semi] == ';' && pd == 0) break;
            semi++;
        }
        emit_single_stmt(ctx, out, src + i, semi - i);
        i = semi < len ? semi + 1 : len;
    }
}

static uint32_t scan_max_cbuf_idx(const char *glsl, int cb_idx) {
    char pat[16];
    int plen = snprintf(pat, sizeof(pat), "cb%d[", cb_idx);
    uint32_t max_i = 0;
    const char *p = glsl;
    while ((p = strstr(p, pat)) != NULL) {
        if (p == glsl || !is_id_char(p[-1])) {
            const char *q = p + plen;
            if (isdigit((unsigned char)*q)) {
                uint32_t idx = (uint32_t)strtoul(q, NULL, 10);
                if (idx + 1 > max_i) max_i = idx + 1;
            }
        }
        p += plen;
    }
    return max_i;
}

static void emit_wgsl_helpers(WStr *s, const ShaderInfo *info, int stage, uint32_t cbuf_nvec[18], uint32_t cbuf_dynamic_used) {
    (void)stage;
    // Dynamic cbuf reader helpers (one per dynamic cbuf, avoids pointer-to-uniform limitations)
    for (int i = 0; i < 18; i++) {
        if (!(cbuf_dynamic_used & (1u << i))) continue;
        uint32_t n = cbuf_nvec[i] ? cbuf_nvec[i] : 1u;
        wsp(s, "fn cbr_%d(off: u32) -> u32 { return cb%d[min(off >> 4u, %uu)][(off >> 2u) & 3u]; }\n",
            i, i, n - 1u);
    }

    // Texture dimension helpers matching translate.c's tsizeN(int l) -> ivec3
    for (int i = 0; i < info->ntex && i < WGPU_MAX_TEX; i++) {
        const ShaderTexture *t = &info->tex[i];
        switch (t->type) {
            case TEXTYPE_1D:
                wsp(s, "fn tsize%d(l: i32) -> vec3<i32> { return vec3<i32>(i32(textureDimensions(t%d, l)), 1, 1); }\n", i, i);
                break;
            case TEXTYPE_1D_ARRAY:
                wsp(s, "fn tsize%d(l: i32) -> vec3<i32> { return vec3<i32>(i32(textureDimensions(t%d, l)), 1, i32(textureNumLayers(t%d))); }\n", i, i, i);
                break;
            case TEXTYPE_3D:
                wsp(s, "fn tsize%d(l: i32) -> vec3<i32> { let d = textureDimensions(t%d, l); return vec3<i32>(i32(d.x), i32(d.y), i32(d.z)); }\n", i, i);
                break;
            case TEXTYPE_2D_ARRAY:
            case TEXTYPE_CUBE_ARRAY:
                wsp(s, "fn tsize%d(l: i32) -> vec3<i32> { let d = textureDimensions(t%d, l); return vec3<i32>(i32(d.x), i32(d.y), i32(textureNumLayers(t%d))); }\n", i, i, i);
                break;
            default:
                wsp(s, "fn tsize%d(l: i32) -> vec3<i32> { let d = textureDimensions(t%d, l); return vec3<i32>(i32(d.x), i32(d.y), 1); }\n", i, i);
                break;
        }
    }

    // Pure 32-bit Maxwell arithmetic/bit helpers (exact equivalents of glsl_prelude + no_int64)
    ws_append(s,
        "fn sx8_i(v: i32) -> i32 { return (v << 24u) >> 24u; }\n"
        "fn sx16_i(v: i32) -> i32 { return (v << 16u) >> 16u; }\n"
        "fn saturate_f(x: f32) -> f32 { return select(clamp(x, 0.0, 1.0), 0.0, x != x); }\n"
        "fn saturate_v2(x: vec2<f32>) -> vec2<f32> { return vec2<f32>(saturate_f(x.x), saturate_f(x.y)); }\n"
        "fn fmin_f(a: f32, b: f32) -> f32 { return select(select(min(a, b), a, b != b), b, a != a); }\n"
        "fn fmax_f(a: f32, b: f32) -> f32 { return select(select(max(a, b), a, b != b), b, a != a); }\n"
        "fn fmz_mul(a: f32, b: f32) -> f32 { return select(a * b, 0.0, a == 0.0 || b == 0.0); }\n"
        "fn fmz_fma(a: f32, b: f32, c: f32) -> f32 { return select(fma(a, b, c), c, a == 0.0 || b == 0.0); }\n"
        "fn clz_u(v: u32) -> u32 { return countLeadingZeros(v); }\n"
        "fn popcount_u(v: u32) -> u32 { return countOneBits(v); }\n"
        "fn uadd_carry(a: u32, b: u32) -> vec2<u32> { let sm = a + b; return vec2<u32>(sm, select(0u, 1u, sm < a)); }\n"
        "fn mulhi_u(a: u32, b: u32) -> u32 {\n"
        "  let a0 = a & 0xFFFFu; let a1 = a >> 16u;\n"
        "  let b0 = b & 0xFFFFu; let b1 = b >> 16u;\n"
        "  let p00 = a0 * b0; let p01 = a0 * b1; let p10 = a1 * b0; let p11 = a1 * b1;\n"
        "  let mid = (p00 >> 16u) + (p01 & 0xFFFFu) + (p10 & 0xFFFFu);\n"
        "  return p11 + (p01 >> 16u) + (p10 >> 16u) + (mid >> 16u);\n"
        "}\n"
        "fn mulhi_i(a: i32, b: i32) -> i32 {\n"
        "  let h = mulhi_u(bitcast<u32>(a), bitcast<u32>(b));\n"
        "  let c1 = select(0u, bitcast<u32>(b), a < 0);\n"
        "  let c2 = select(0u, bitcast<u32>(a), b < 0);\n"
        "  return bitcast<i32>(h - c1 - c2);\n"
        "}\n"
        "fn bfe_u(v: u32, ctl: u32) -> u32 {\n"
        "  let pos = ctl & 0xFFu; let ln = (ctl >> 8u) & 0xFFu;\n"
        "  if (ln == 0u || pos >= 32u) { return 0u; }\n"
        "  return extractBits(v, pos, min(ln, 32u - pos));\n"
        "}\n"
        "fn bfe_s(v: u32, ctl: u32) -> u32 {\n"
        "  let pos = ctl & 0xFFu; let ln = (ctl >> 8u) & 0xFFu;\n"
        "  if (ln == 0u) { return 0u; }\n"
        "  if (pos >= 32u) { return select(0u, 0xFFFFFFFFu, bitcast<i32>(v) < 0); }\n"
        "  return bitcast<u32>(extractBits(bitcast<i32>(v), pos, min(ln, 32u - pos)));\n"
        "}\n"
        "fn bfi_u(ins: u32, ctl: u32, base: u32) -> u32 {\n"
        "  let pos = ctl & 0xFFu; let ln = (ctl >> 8u) & 0xFFu;\n"
        "  if (ln == 0u || pos >= 32u) { return base; }\n"
        "  return insertBits(base, ins, pos, min(ln, 32u - pos));\n"
        "}\n"
        "fn fswzadd(a: f32, b: f32, swz: u32, lane: u32) -> f32 {\n"
        "  let m = (swz >> ((lane & 3u) * 2u)) & 3u;\n"
        "  let ma = select(select(1.0, 0.0, m == 3u), -1.0, m == 1u);\n"
        "  let mb = select(1.0, -1.0, m == 2u);\n"
        "  return a * ma + b * mb;\n"
        "}\n"
        "fn h2f(h: u32) -> f32 {\n"
        "  let sg = (h & 0x8000u) << 16u; let e = (h >> 10u) & 0x1Fu; let m = h & 0x3FFu;\n"
        "  if (e == 0u) { let d = f32(m) * 5.9604644775390625e-8; return select(d, -d, sg != 0u); }\n"
        "  if (e == 31u) { return bitcast<f32>(sg | 0x7F800000u | (m << 13u)); }\n"
        "  return bitcast<f32>(sg | ((e + 112u) << 23u) | (m << 13u));\n"
        "}\n"
        "fn unpack_h2(v: u32) -> vec2<f32> { return vec2<f32>(h2f(v & 0xFFFFu), h2f(v >> 16u)); }\n"
        "fn hx(v: u32, swz: u32) -> vec2<f32> {\n"
        "  if (swz == 1u) { return vec2<f32>(bitcast<f32>(v)); }\n"
        "  let h = unpack_h2(v);\n"
        "  return select(select(h, h.yy, swz == 3u), h.xx, swz == 2u);\n"
        "}\n"
        "fn hpack(r: vec2<f32>, merge: u32, old: u32) -> u32 {\n"
        "  if (merge == 1u) { return bitcast<u32>(r.x); }\n"
        "  let lo = pack2x16float(vec2<f32>(r.x, 0.0));\n"
        "  let hi = pack2x16float(vec2<f32>(r.y, 0.0));\n"
        "  if (merge == 2u) { return (old & 0xFFFF0000u) | lo; }\n"
        "  if (merge == 3u) { return (old & 0xFFFFu) | (hi << 16u); }\n"
        "  return lo | (hi << 16u);\n"
        "}\n"
        "fn prmt(a: u32, b: u32, sel: u32) -> u32 {\n"
        "  var r: u32 = 0u;\n"
        "  for (var i: u32 = 0u; i < 4u; i = i + 1u) {\n"
        "    let sv = (sel >> (i * 4u)) & 7u;\n"
        "    let bt = select((b >> ((sv - 4u) * 8u)) & 0xFFu, (a >> (sv * 8u)) & 0xFFu, sv < 4u);\n"
        "    r = r | (bt << (i * 8u));\n"
        "  }\n"
        "  return r;\n"
        "}\n"
        "fn shf_r(hi: u32, lo: u32, sh: u32) -> u32 { let k = sh & 31u; return select((lo >> k) | (hi << (32u - k)), lo, k == 0u); }\n"
        "fn shf_l(hi: u32, lo: u32, sh: u32) -> u32 { let k = sh & 31u; return select((hi << k) | (lo >> (32u - k)), hi, k == 0u); }\n"
    );
}

char *wgpu_glsl_to_wgsl(const ShaderInfo *info, int stage, const ShaderKey *key, WgpuProgram *out_prog) {
    if (!info || !info->msl) return NULL;
    const char *glsl = info->msl;

    // Extract the body of `void main() { ... }`
    const char *mstart = strstr(glsl, "void main() {");
    if (!mstart) return NULL;
    mstart += strlen("void main() {");
    const char *mend = strrchr(mstart, '}');
    if (!mend || mend <= mstart) return NULL;
    size_t body_len = (size_t)(mend - mstart);

    // Pre-scan cbuf sizes and dynamic usage
    uint32_t cbuf_nvec[18] = {0};
    for (int i = 0; i < 18; i++) {
        if (!(info->cbuf_mask & (1u << i))) continue;
        uint32_t n = info->cbuf_size[i] / 16u;
        uint32_t scanned = scan_max_cbuf_idx(glsl, i);
        if (scanned > n) n = scanned;
        if ((info->cbuf_dynamic & (1u << i)) && n < 4096u) n = 4096u;
        if (n == 0) n = 16u;
        // Cap uniform buffer at 64 KB (4096 vec4)
        if (n > 4096u) n = 4096u;
        cbuf_nvec[i] = n;
    }

    int slot_idx = (stage == STAGE_FRAGMENT) ? 1 : 0;
    bool uses_rscale = info->uses_rscale && (stage != STAGE_VERTEX);
    bool uses_tint = info->uses_tint && (stage == STAGE_FRAGMENT);
    bool uses_alpha_ref = (stage == STAGE_FRAGMENT) && (strstr(glsl, "alpha_ref") != NULL);
    bool uses_gmem = info->uses_gmem;

    // Convert body first so we know exact dynamic cbuf usage
    ConvCtx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.info = info;
    ctx.key = key;
    ctx.stage = stage;

    WStr body_wgsl = {0};
    convert_block(&ctx, &body_wgsl, mstart, body_len);

    // Record reflection on WgpuProgram for explicit bind group layouts
    uint32_t cbuf_storage_mask = 0;
    {
        int ubo_used = 0;
        for (int i = 0; i < 18; i++) {
            if (!(info->cbuf_mask & (1u << i))) continue;
            if (ubo_used < 12) ubo_used++;
            else cbuf_storage_mask |= (1u << i);
        }
    }
    if (out_prog && (stage == STAGE_VERTEX || stage == STAGE_FRAGMENT)) {
        out_prog->cbuf_mask[slot_idx] = info->cbuf_mask;
        out_prog->cbuf_storage_mask[slot_idx] = cbuf_storage_mask;
        memcpy(out_prog->cbuf_nvec[slot_idx], cbuf_nvec, sizeof(cbuf_nvec));
        int nt = info->ntex < WGPU_MAX_TEX ? info->ntex : WGPU_MAX_TEX;
        out_prog->ntex[slot_idx] = (uint8_t)nt;
        for (int i = 0; i < nt; i++) out_prog->tex[slot_idx][i] = info->tex[i];
        out_prog->uses_rscale[slot_idx] = uses_rscale;
        out_prog->uses_tint[slot_idx] = uses_tint;
        out_prog->uses_alpha_ref[slot_idx] = uses_alpha_ref;
        out_prog->uses_gmem[slot_idx] = uses_gmem;
        out_prog->uses_gmem_store[slot_idx] = info->uses_gmem_store;
    }

    WStr s = {0};
    uint32_t group = (stage == STAGE_FRAGMENT) ? 1u : 0u;

    // 1. Bindings (max 12 uniform buffers per stage in WebGPU; overflow + sys buffers use storage, read)
    for (int i = 0; i < 18; i++) {
        if (!(info->cbuf_mask & (1u << i))) continue;
        const char *as = (cbuf_storage_mask & (1u << i)) ? "storage, read" : "uniform";
        wsp(&s, "@group(%u) @binding(%d) var<%s> cb%d: array<vec4<u32>, %u>;\n",
            group, i, as, i, cbuf_nvec[i]);
    }
    if (uses_gmem) {
        wsp(&s, "@group(%u) @binding(%d) var<storage, %s> gmem_: array<u32>;\n",
            group, GMEM_BUFFER_INDEX, info->uses_gmem_store ? "read_write" : "read");
    }
    if (uses_rscale) {
        wsp(&s, "@group(%u) @binding(18) var<storage, read> rscale: array<vec4<f32>, 67>;\n", group);
    }
    if (uses_tint) {
        wsp(&s, "@group(%u) @binding(19) var<storage, read> ltint: array<vec4<f32>, 2>;\n", group);
    }
    if (uses_alpha_ref) {
        wsp(&s, "@group(%u) @binding(%d) var<storage, read> alpha_ref: vec4<f32>;\n", group, ALPHA_REF_BUFFER_INDEX);
    }
    for (int i = 0; i < info->ntex && i < WGPU_MAX_TEX; i++) {
        const ShaderTexture *t = &info->tex[i];
        wsp(&s, "@group(%u) @binding(%d) var t%d: %s;\n",
            group, 32 + i, i, wgsl_tex_type(t->type, t->shadow));
        wsp(&s, "@group(%u) @binding(%d) var s%d: %s;\n",
            group, 96 + i, i, t->shadow ? "sampler_comparison" : "sampler");
    }

    // 2. Helper functions
    emit_wgsl_helpers(&s, info, stage, cbuf_nvec, ctx.cbuf_dynamic_used);

    // 3. Entry point signature & I/O structs
    if (stage == STAGE_VERTEX) {
        ws_append(&s, "struct VsIn {\n");
        for (int i = 0; i < 32; i++) {
            if (!(info->attr_mask & (1u << i))) continue;
            int kind = key ? key->attr_kind[i] : 0;
            const char *vt = kind == 1 ? "vec4<i32>" : (kind == 2 ? "vec4<u32>" : "vec4<f32>");
            wsp(&s, "  @location(%d) a%d: %s,\n", i, i, vt);
        }
        ws_append(&s, "};\nstruct VsOut {\n  @builtin(position) pos: vec4<f32>,\n");
        for (int i = 0; i < 32; i++) {
            if (!(info->out_mask & (1u << i))) continue;
            wsp(&s, "  @location(%d) v%d: vec4<f32>,\n", i, i);
        }
        ws_append(&s, "};\n@vertex fn vs_main(");
        if (info->attr_mask) ws_append(&s, "in: VsIn, ");
        ws_append(&s, "@builtin(vertex_index) vid: u32, @builtin(instance_index) iid: u32) -> VsOut {\n");
        ws_append(&s, "  var out: VsOut;\n");
        if (info->writes_point_size) ws_append(&s, "  var _psize: f32 = 0.0;\n");
        if (body_wgsl.buf) ws_append_n(&s, body_wgsl.buf, body_wgsl.len);
        ws_append(&s, "  return out;\n}\n");
    } else if (stage == STAGE_FRAGMENT) {
        ws_append(&s, "struct FsIn {\n  @builtin(position) pos: vec4<f32>,\n");
        for (int i = 0; i < 32; i++) {
            if (!(info->attr_mask & (1u << i))) continue;
            wsp(&s, "  @location(%d) v%d: vec4<f32>,\n", i, i);
        }
        ws_append(&s, "};\nstruct FsOut {\n");
        int nrt = 0;
        for (int rt = 0; rt < 8; rt++) {
            if (!((info->out_mask >> (rt * 4)) & 0xF)) continue;
            int kind = key ? key->rt_kind[rt] : 0;
            const char *rt_t = kind == 1 ? "vec4<i32>" : (kind == 2 ? "vec4<u32>" : "vec4<f32>");
            wsp(&s, "  @location(%d) c%d: %s,\n", rt, rt, rt_t);
            nrt++;
        }
        if (nrt == 0) ws_append(&s, "  @location(0) c0: vec4<f32>,\n");
        if (info->writes_depth) ws_append(&s, "  @builtin(frag_depth) depth: f32,\n");
        ws_append(&s, "};\n@fragment fn fs_main(in: FsIn, @builtin(front_facing) front_facing: bool) -> FsOut {\n");
        ws_append(&s, "  var out: FsOut;\n");
        if (nrt == 0) ws_append(&s, "  out.c0 = vec4<f32>(0.0, 0.0, 0.0, 1.0);\n");
        if (body_wgsl.buf) ws_append_n(&s, body_wgsl.buf, body_wgsl.len);
        ws_append(&s, "  return out;\n}\n");
    } else {
        ws_append(&s, "@compute @workgroup_size(1, 1, 1) fn cs_main(@builtin(local_invocation_id) tid: vec3<u32>, @builtin(workgroup_id) ctaid: vec3<u32>) {\n");
        if (body_wgsl.buf) ws_append_n(&s, body_wgsl.buf, body_wgsl.len);
        ws_append(&s, "}\n");
    }

    ws_free(&body_wgsl);
    return ws_take(&s);
}

#endif // !MHGU_NULL_BACKEND && __EMSCRIPTEN__
