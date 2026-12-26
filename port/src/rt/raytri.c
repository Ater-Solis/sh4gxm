// Scalar ray/triangle intersection: retain the recompiled x87 operation order and
// float spills, while avoiding nine guest indirect calls in the collision loop.
#include "rt.h"
#include <stdlib.h>

extern void F_00573a20_orig(CPU *c);
extern unsigned g_frame;
static inline float dot3(const float *a, const float *b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
static inline void cross3(float *r, const float *a, const float *b) {
    r[0] = b[2] * a[1] - a[2] * b[1];
    r[1] = a[2] * b[0] - b[2] * a[0];
    r[2] = a[0] * b[1] - b[0] * a[1];
}

static void raytri_fast(CPU *c) {
    HOSTFN;
    static int enabled = -1;
    if (enabled < 0) { const char *s = getenv("SH4_RAYTRI"); enabled = !s || atoi(s) != 0; }
    if (!enabled || R32(0x13dc3dc) != 0x401ec0 || R32(0x13dc3e8) != 0x401570 || R32(0x13dc3ec) != 0x41abc0) {
        F_00573a20_orig(c); return;
    }
    uint32_t a[8];
    for (unsigned i = 0; i < 8; i++) a[i] = ARG(i + 1);
    W32(a[0] + 12, 0); W32(a[4] + 12, 0); W32(a[3] + 12, 0); W32(a[2] + 12, 0);
    float origin[3], dir[3], v0[3], v1[3], v2[3];
    memcpy(origin, mb + a[0], 12); memcpy(dir, mb + a[1], 12);
    memcpy(v0, mb + a[2], 12); memcpy(v1, mb + a[3], 12); memcpy(v2, mb + a[4], 12);
    float e1[3] = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
    float e2[3] = { v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2] };
    float p[3], s[3], q[3];
    cross3(p, dir, e2);
    float det = dot3(e1, p), ca = fabsf(det), cb = 0x1.4f8b58p-17f;
    unsigned hit = 0;
    if (ca < cb) goto end;
    float inv = 1.0f / det;
    s[0] = origin[0] - v0[0]; s[1] = origin[1] - v0[1]; s[2] = origin[2] - v0[2];
    float uf = dot3(s, p) * inv;
    ca = uf; cb = 0.0f; if (uf < 0.0f) goto end;
    ca = uf; cb = 1.0f; if (uf > 1.0f) goto end;
    cross3(q, s, e1);
    float vf = dot3(dir, q) * inv;
    ca = vf; cb = 0.0f; if (vf < 0.0f) goto end;
    ca = vf + uf; cb = 1.0f; if (ca > 1.0f) goto end;
    if (a[5]) W32(a[5], rt_u32f(uf));
    if (a[6]) W32(a[6], rt_u32f(vf));
    float t = dot3(e2, q) * inv;
    if (a[7]) W32(a[7], rt_u32f(t));
    ca = t; cb = 0.0f; hit = t >= 0.0f;
end:
    rt_fcom(c, (double)ca, (double)cb);
    c->eax = hit;
    c->esp += 4;
}

static void raytri_verify(CPU *c, unsigned target) {
    HOSTFN;
    uint32_t a[8]; unsigned size[8];
    uint8_t before[8][16], expected[8][16];
    for (unsigned i = 0; i < 8; i++) {
        a[i] = ARG(i + 1); size[i] = i < 5 ? 16 : a[i] ? 4 : 0;
        if (size[i]) memcpy(before[i], mb + a[i], size[i]);
    }
    CPU initial = *c;
    F_00573a20_orig(c);
    CPU reference = *c;
    for (unsigned i = 0; i < 8; i++) if (size[i]) memcpy(expected[i], mb + a[i], size[i]);
    for (unsigned i = 0; i < 8; i++) if (size[i]) memcpy(mb + a[i], before[i], size[i]);
    *c = initial;
    raytri_fast(c);
    int ok = c->eax == reference.eax && c->esp == reference.esp && c->ebx == reference.ebx &&
             c->esi == reference.esi && c->edi == reference.edi && c->ebp == reference.ebp &&
             c->ftop == reference.ftop && c->fsw == reference.fsw;
    for (unsigned i = 0; i < 8; i++) if (size[i] && memcmp(expected[i], mb + a[i], size[i])) ok = 0;
    for (unsigned i = 0; i < 6; i++) {
        unsigned slot = (initial.ftop + i) % 8;
        if (memcmp(&c->st[slot], &reference.st[slot], sizeof(double))) ok = 0;
    }
    static unsigned checked;
    if (!ok) rt_fatal("[raytri-verify] mismatch at call %u, result %u/%u status %x/%x", checked, c->eax, reference.eax, c->fsw, reference.fsw);
    if (++checked == target) rt_log("[raytri-verify] frame=%u %u real calls: bit-identical outputs, results, x87 status and preserved registers\n", g_frame, checked);
}

void nat_raytri(CPU *c) {
    static unsigned verify_left, verify_target;
    static int init;
    if (!init) {
        init = 1;
        const char *s = getenv("SH4_RAYTRI_VERIFY");
        if (s) verify_left = verify_target = (unsigned)strtoul(s, NULL, 10);
        s = getenv("SH4_RAYTRI");
        rt_log("[raytri] scalar native=%d verification_calls=%u\n", !s || atoi(s) != 0, verify_target);
    }
    if (verify_left) { raytri_verify(c, verify_target); verify_left--; }
    else raytri_fast(c);
}
