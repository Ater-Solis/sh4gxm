// Host tool: extracts all D3D8 VS (210 static table entries with exact decls)
// and valid D3D8 PS shaders from SILENT HILL 4.exe, translating them into
// byte-identical Cg sources matching port/src/d3d8/gxm/gxm_shader.c for psp2cgc.exe.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include "../port/src/d3d8/shader_translate.h"

void rt_log(const char *fmt, ...) { (void)fmt; }

static uint64_t gxm_fnv1a(const void *data, size_t len, uint64_t h) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < len; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

typedef struct { char *s; size_t n, cap; } CgStr;
static void cg_sp(CgStr *b, const char *fmt, ...) {
    va_list ap;
    for (;;) {
        va_start(ap, fmt);
        int k = vsnprintf(b->s ? b->s + b->n : NULL, b->s ? b->cap - b->n : 0, fmt, ap);
        va_end(ap);
        if (b->s && b->n + (size_t)k < b->cap) { b->n += (size_t)k; return; }
        b->cap = (b->cap + (size_t)k + 1) * 2;
        b->s = (char *)realloc(b->s, b->cap);
    }
}

static const char *const AV_SEM[16] = {
    "POSITION", "BLENDWEIGHT", "NORMAL", "COLOR0", "COLOR1", "FOGCOORD", "PSIZE", "BLENDINDICES",
    "TEXCOORD0", "TEXCOORD1", "TEXCOORD2", "TEXCOORD3", "TEXCOORD4", "TEXCOORD5", "TEXCOORD6", "TEXCOORD7"
};

static void emit_cg_file(const char *out_dir, const char *cg, int stype, int fp_fast) {
    uint64_t h = gxm_fnv1a(cg, strlen(cg),
        0xcbf29ce484222325ull ^ ((uint64_t)stype << 16) ^ (fp_fast ? 0x563aull : 0x563bull));
    char path[512];
    snprintf(path, sizeof path, "%s/%016llx_%d_%d.cg", out_dir, (unsigned long long)h, stype, fp_fast);
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(cg, 1, strlen(cg), f); fclose(f); }
}

static void emit_vs_variant(const char *out_dir, const uint32_t *tokens, const uint8_t reg_nc[16], uint32_t bgra) {
    int err = 0;
    char *glsl = vs_translate_ex(tokens, bgra, &err);
    if (!glsl || err) { shader_translate_free(glsl); return; }

    uint32_t used_v = 0;
    for (int i = 0; i < 16; i++) {
        char needle[24];
        snprintf(needle, sizeof needle, "attribute vec4 aV%d;", i);
        if (strstr(glsl, needle)) used_v |= 1u << i;
    }
    const char *mstart = strstr(glsl, "void main() {");
    const char *glpos  = mstart ? strstr(mstart, "gl_Position =") : NULL;
    if (!mstart || !glpos) { shader_translate_free(glsl); return; }
    mstart += strlen("void main() {");

    CgStr b = {0};
    cg_sp(&b,
        "#define vec2 float2\n"
        "#define vec3 float3\n"
        "#define vec4 float4\n"
        "#define mix lerp\n"
        "#define fract frac\n"
        "#define inversesqrt rsqrt\n"
        "float4 lessThan(float4 a, float4 b) { return float4(a.x<b.x, a.y<b.y, a.z<b.z, a.w<b.w); }\n"
        "float4 greaterThanEqual(float4 a, float4 b) { return float4(a.x>=b.x, a.y>=b.y, a.z>=b.z, a.w>=b.w); }\n"
        "float rcp_(float x) { return x == 0.0 ? 1.0e30 : 1.0 / x; }\n"
        "float rsq_(float x) { return x == 0.0 ? 1.0e30 : rsqrt(abs(x)); }\n"
        "void main(\n");
    for (int i = 0; i < 16; i++) {
        if (!(used_v & (1u << i))) continue;
        const char *ct = reg_nc[i] == 1 ? "float" : reg_nc[i] == 2 ? "float2" : reg_nc[i] == 3 ? "float3" : "float4";
        cg_sp(&b, "  %s _aV%d : %s,\n", ct, i, AV_SEM[i]);
    }
    cg_sp(&b,
        "  uniform float4 c[96],\n"
        "  uniform float4 uFlip,\n"
        "  out float4 o_pos : POSITION,\n"
        "  out float4 vD0   : COLOR0,\n"
        "  out float4 vD1   : COLOR1,\n"
        "  out float4 vT0   : TEXCOORD0,\n"
        "  out float4 vT1   : TEXCOORD1,\n"
        "  out float4 vT2   : TEXCOORD2,\n"
        "  out float4 vT3   : TEXCOORD3,\n"
        "  out float  vFog  : FOG)\n{\n");
    for (int i = 0; i < 16; i++) {
        if (!(used_v & (1u << i))) continue;
        if (reg_nc[i] == 1)      cg_sp(&b, "  float4 aV%d = float4(_aV%d, 0.0, 0.0, 1.0);\n", i, i);
        else if (reg_nc[i] == 2) cg_sp(&b, "  float4 aV%d = float4(_aV%d, 0.0, 1.0);\n", i, i);
        else if (reg_nc[i] == 3) cg_sp(&b, "  float4 aV%d = float4(_aV%d, 1.0);\n", i, i);
        else                     cg_sp(&b, "  float4 aV%d = _aV%d;\n", i, i);
    }
    size_t blen = (size_t)(glpos - mstart);
    cg_sp(&b, "%.*s", (int)blen, mstart);
    cg_sp(&b,
        "  o_pos = float4(oPos.x, oPos.y * uFlip.x, oPos.z * 2.0 - oPos.w, oPos.w);\n"
        "  vD0 = saturate(oD0); vD1 = saturate(oD1);\n"
        "  vT0 = oT0; vT1 = oT1; vT2 = oT2; vT3 = oT3;\n"
        "  vFog = saturate(oFog.x);\n}\n");

    emit_cg_file(out_dir, b.s, 0, 0);
    free(b.s);
    shader_translate_free(glsl);
}

static void emit_alpha_test_and_fog(CgStr *b, int alpha_test, int alpha_func, int fog_on) {
    if (alpha_test && alpha_func >= 1 && alpha_func < 8) {
        cg_sp(b, "  float _a = floor(col.w * 255.0 + 0.5);\n  float _r = floor(uARef * 255.0 + 0.5);\n");
        switch (alpha_func) {
        case 1: cg_sp(b, "  discard;\n"); break;
        case 2: cg_sp(b, "  if (!(_a <  _r)) discard;\n"); break;
        case 3: cg_sp(b, "  if (!(_a == _r)) discard;\n"); break;
        case 4: cg_sp(b, "  if (!(_a <= _r)) discard;\n"); break;
        case 5: cg_sp(b, "  if (!(_a >  _r)) discard;\n"); break;
        case 6: cg_sp(b, "  if (!(_a != _r)) discard;\n"); break;
        case 7: cg_sp(b, "  if (!(_a >= _r)) discard;\n"); break;
        default: break;
        }
    }
    if (fog_on) {
        cg_sp(b, "  col.xyz = lerp(uFogC.xyz, col.xyz, saturate(vFog));\n");
    }
}

static void emit_ps_variant(const char *out_dir, const char *glsl_body, int alpha_test, int alpha_func, int fog_on) {
    CgStr b = {0};
    cg_sp(&b,
        "#define vec2 float2\n"
        "#define vec3 float3\n"
        "#define vec4 float4\n"
        "#define mix lerp\n"
        "#define fract frac\n"
        "#define texture2D tex2D\n"
        "#define s0 uS0\n"
        "#define s1 uS1\n"
        "#define s2 uS2\n"
        "#define s3 uS3\n"
        "float4 greaterThanEqual(float4 a, float4 b) { return float4(a.x>=b.x, a.y>=b.y, a.z>=b.z, a.w>=b.w); }\n"
        "bool3 lessThan(float3 a, float3 b) { return bool3(a.x<b.x, a.y<b.y, a.z<b.z); }\n");
    for (int s = 0; s < 4; s++)
        cg_sp(&b, "uniform sampler2D uS%d;\nfloat4 tex%d(float4 uv) { return tex2D(uS%d, uv.xy); }\n", s, s, s);
    cg_sp(&b,
        "float4 main(\n"
        "  float4 vD0  : COLOR0,\n"
        "  float4 vD1  : COLOR1,\n"
        "  float4 vT0  : TEXCOORD0,\n"
        "  float4 vT1  : TEXCOORD1,\n"
        "  float4 vT2  : TEXCOORD2,\n"
        "  float4 vT3  : TEXCOORD3,\n"
        "  float  vFog : FOG,\n"
        "  uniform float4 pc[8],\n"
        "  uniform float4 uFogC,\n"
        "  uniform float  uARef) : COLOR\n{\n"
        "  float4 col = float4(0.0, 0.0, 0.0, 1.0);\n"
        "%s", glsl_body);
    emit_alpha_test_and_fog(&b, alpha_test, alpha_func, fog_on);
    cg_sp(&b, "  return col;\n}\n");
    emit_cg_file(out_dir, b.s, 1, 0);
    free(b.s);
}

typedef struct { uint32_t va, raw, size; int exec; } PeSec;
static uint8_t *g_exe;
static size_t g_exe_sz;
static PeSec g_secs[96];
static int g_nsecs;

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int pe_at(uint32_t va, uint32_t *out) {
    for (int i = 0; i < g_nsecs; i++) {
        if (va >= g_secs[i].va && va - g_secs[i].va + 4 <= g_secs[i].size) {
            *out = rd32(g_exe + g_secs[i].raw + (va - g_secs[i].va));
            return 1;
        }
    }
    return 0;
}
static const uint32_t *pe_ptr(uint32_t va, size_t *max_words) {
    for (int i = 0; i < g_nsecs; i++) {
        if (va >= g_secs[i].va && va - g_secs[i].va + 4 <= g_secs[i].size) {
            size_t off = va - g_secs[i].va;
            *max_words = (g_secs[i].size - off) / 4;
            return (const uint32_t *)(g_exe + g_secs[i].raw + off);
        }
    }
    return NULL;
}

static int parse_decl(uint32_t decl_va, uint8_t reg_nc[16], uint32_t *out_bgra) {
    for (int i = 0; i < 16; i++) reg_nc[i] = 4;
    uint32_t bgra = 0;
    for (uint32_t k = 0; k < 64; k++) {
        uint32_t tk;
        if (!pe_at(decl_va + k * 4, &tk)) return 0;
        if (tk == 0xffffffffu) { *out_bgra = bgra; return 1; }
        uint32_t ty = tk >> 29;
        if (ty == 4) { k += ((tk >> 25) & 0xfu) * 4; continue; }
        if (ty == 2 && !(tk & (1u << 28))) {
            uint32_t reg = tk & 15u;
            uint32_t dt  = (tk >> 16) & 0xfu;
            if (dt == 4) bgra |= 1u << reg;
            if (reg < 16u) reg_nc[reg] = (dt == 0) ? 1 : (dt == 1 || dt == 6) ? 2 : (dt == 2) ? 3 : 4;
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: sh4_exe_to_cg <sh4.exe> <out_cg_dir>\n"); return 1; }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    fseek(f, 0, SEEK_END);
    g_exe_sz = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    g_exe = (uint8_t *)malloc(g_exe_sz);
    if (!g_exe || fread(g_exe, 1, g_exe_sz, f) != g_exe_sz) { fclose(f); return 1; }
    fclose(f);

    uint32_t pe = rd32(g_exe + 0x3c);
    uint16_t nsec = (uint16_t)(g_exe[pe + 6] | (g_exe[pe + 7] << 8));
    uint16_t optsz = (uint16_t)(g_exe[pe + 20] | (g_exe[pe + 21] << 8));
    uint32_t base = rd32(g_exe + pe + 24 + 28);
    for (int i = 0; i < nsec && i < 96; i++) {
        uint32_t at = pe + 24 + optsz + (uint32_t)i * 40;
        g_secs[g_nsecs].va = base + rd32(g_exe + at + 12);
        g_secs[g_nsecs].raw = rd32(g_exe + at + 20);
        g_secs[g_nsecs].size = rd32(g_exe + at + 16);
        g_secs[g_nsecs].exec = (rd32(g_exe + at + 36) & 0x20000000u) != 0;
        g_nsecs++;
    }

    int vs_n = 0, ps_n = 0;
    for (int si = 0; si < g_nsecs; si++) {
        if (g_secs[si].exec) continue;
        for (uint32_t off = 0; off + 16 <= g_secs[si].size; off += 4) {
            const uint8_t *p = g_exe + g_secs[si].raw + off;
            if (rd32(p) != 0xffffffffu) continue;
            uint32_t decl = rd32(p + 4), func = rd32(p + 8), stride = rd32(p + 12);
            if (stride > 1024 || (stride & 3u)) continue;
            uint32_t first_tok = 0;
            if (!pe_at(func, &first_tok) || first_tok != 0xfffe0101u) continue;
            uint8_t reg_nc[16]; uint32_t bgra = 0;
            if (!parse_decl(decl, reg_nc, &bgra)) continue;
            size_t maxw = 0;
            const uint32_t *tok = pe_ptr(func, &maxw);
            if (!tok) continue;
            emit_vs_variant(argv[2], tok, reg_nc, bgra);
            vs_n++;
        }
    }

    static const int afs[] = {0, 1, 2, 3, 4, 5, 6, 7, 8};
    for (int si = 0; si < g_nsecs; si++) {
        if (g_secs[si].exec) continue;
        for (uint32_t off = 0; off + 8 <= g_secs[si].size; off += 4) {
            uint32_t w = rd32(g_exe + g_secs[si].raw + off);
            if ((w & 0xffff0000u) != 0xffff0000u) continue;
            uint32_t ver = w & 0xffffu;
            if (ver < 0x0101u || ver > 0x0104u) continue;
            const uint32_t *tok = (const uint32_t *)(g_exe + g_secs[si].raw + off);
            size_t maxw = (g_secs[si].size - off) / 4;
            int found_end = 0;
            for (size_t k = 1; k < maxw && k < 256; k++) {
                if (tok[k] == 0x0000ffffu) { found_end = 1; break; }
            }
            if (!found_end) continue;
            int err = 0;
            char *body = ps_translate(tok, &err);
            if (body && !err && strlen(body) > 10) {
                ps_n++;
                for (int ai = 0; ai < 9; ai++)
                    for (int fog = 0; fog < 2; fog++)
                        emit_ps_variant(argv[2], body, afs[ai] != 0, afs[ai], fog);
            }
            shader_translate_free(body);
        }
    }

    printf("Translated %d VS and %d PS from %s\n", vs_n, ps_n, argv[1]);
    free(g_exe);
    return 0;
}
