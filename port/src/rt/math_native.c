// Native ARM implementations of SH4's hottest Core 0 math, scene-graph, and collision kernels,
// identified via SH4_PROFILE in the 5-dog subway station:
//   Wave 1 (~14.0% Core 0):
//     0x573bc0 (5.7%): slab ray-AABB intersection
//     0x41ed00 (3.6%): point-in-AABB test
//     0x401220 (3.4%): 4x4 float matrix multiply
//     0x402060 (1.3%): 4x4 float matrix copy
//   Wave 2 (~12.2% Core 0):
//     0x419ca0 (2.8%): recursive scene-graph dirty-flag propagation (+ 0x419c60 twin)
//     0x41d7b0 (2.1%): BVH segment-AABB recursive traversal
//     0x574300 (1.8%): quaternion rotate vec3
//     0x421d70 (1.5%): quaternion SLERP
//     0x41e880 (1.5%): segment-AABB intersection (+ 0x419be0 vec3 lerp)
//     0x41ee50 (1.3%): point-in-AABB or segment-AABB hit test
//     0x41ac30 (1.2%): vec3 normalize
#include "rt.h"
#include <math.h>
#include <string.h>

extern void F_00420c40(CPU *c);

// ---- Inline geometry helpers shared across collision kernels ----

static inline int point_in_aabb_impl(const float bmin[3], const float bmax[3], const float pt[3]) {
    return (bmax[0] - pt[0] >= 0.0f) &&
           (bmax[1] - pt[1] >= 0.0f) &&
           (bmax[2] - pt[2] >= 0.0f) &&
           (pt[0] - bmin[0] >= 0.0f) &&
           (pt[1] - bmin[1] >= 0.0f) &&
           (pt[2] - bmin[2] >= 0.0f);
}

static inline int ray_aabb_impl(const float orig[3], const float dir[3],
                                const float bmin[3], const float bmax[3],
                                float eps, float one, float *out_t) {
    float tmin = rt_f32(0xfe967699u); // -1e38f
    float tmax = rt_f32(0x7e967699u); // +1e38f

    for (int i = 0; i < 3; i++) {
        float d = dir[i];
        float ad = d < 0.0f ? -d : d;
        if (ad <= eps) {
            if (orig[i] < bmin[i] || orig[i] > bmax[i])
                return 0;
        } else {
            float inv = one / d;
            float t1 = (bmax[i] - orig[i]) * inv;
            float t2 = (bmin[i] - orig[i]) * inv;
            if (t1 <= t2) {
                if (t1 > tmin) tmin = t1;
                if (t2 < tmax) tmax = t2;
            } else {
                if (t2 > tmin) tmin = t2;
                if (t1 < tmax) tmax = t1;
            }
            if (tmin > tmax || tmax < 0.0f)
                return 0;
        }
    }
    *out_t = (tmin > 0.0f) ? tmin : tmax;
    return 1;
}

// ---- Wave 1 kernels ----

// 0x41ed00: int point_in_aabb(const float box[8], const float pt[3])
// box[0..2] = min xyz, box[4..6] = max xyz. Returns 1 iff min <= pt <= max.
void nat_point_in_aabb(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t box_p = R32(c->esp + 4u);
    uint32_t pt_p  = R32(c->esp + 8u);
    float bmin[3], bmax[3], pt[3];
    memcpy(bmin, mb + box_p, 12);
    memcpy(bmax, mb + box_p + 16u, 12);
    memcpy(pt,   mb + pt_p, 12);
    c->eax = (uint32_t)point_in_aabb_impl(bmin, bmax, pt);
    c->esp += 4u;
}

// 0x573bc0: int ray_aabb(const float orig[3], const float dir[3],
//                        const float bmin[3], const float bmax[3], float *out_t)
void nat_ray_aabb(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t orig_p = R32(c->esp + 4u);
    uint32_t dir_p  = R32(c->esp + 8u);
    uint32_t bmin_p = R32(c->esp + 12u);
    uint32_t bmax_p = R32(c->esp + 16u);
    uint32_t out_p  = R32(c->esp + 20u);

    float orig[3], dir[3], bmin[3], bmax[3], t;
    memcpy(orig, mb + orig_p, 12);
    memcpy(dir,  mb + dir_p,  12);
    memcpy(bmin, mb + bmin_p, 12);
    memcpy(bmax, mb + bmax_p, 12);

    float eps = rt_f32(R32(0x5b79ccu));
    float one = rt_f32(R32(0x5b729cu));
    if (ray_aabb_impl(orig, dir, bmin, bmax, eps, one, &t)) {
        W32(out_p, rt_u32f(t));
        c->eax = 1;
    } else {
        c->eax = 0;
    }
    c->esp += 4u;
}

// 0x401220: float *mat4_mul(float *out, const float *b, const float *a)
// Computes out[r][c] = sum_k a[r][k] * b[k][c], safe for aliasing.
void nat_mat4_mul(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t out_p = R32(c->esp + 4u);
    uint32_t b_p   = R32(c->esp + 8u);
    uint32_t a_p   = R32(c->esp + 12u);

    float a[16], b[16], r[16];
    memcpy(b, mb + b_p, 64);
    memcpy(a, mb + a_p, 64);

    for (int i = 0; i < 4; i++) {
        float a0 = a[i * 4 + 0], a1 = a[i * 4 + 1], a2 = a[i * 4 + 2], a3 = a[i * 4 + 3];
        r[i * 4 + 0] = a3 * b[12] + a2 * b[8]  + a1 * b[4] + a0 * b[0];
        r[i * 4 + 1] = a3 * b[13] + a2 * b[9]  + a1 * b[5] + a0 * b[1];
        r[i * 4 + 2] = a3 * b[14] + a2 * b[10] + a1 * b[6] + a0 * b[2];
        r[i * 4 + 3] = a3 * b[15] + a2 * b[11] + a1 * b[7] + a0 * b[3];
    }
    memcpy(mb + out_p, r, 64);
    c->eax = out_p;
    c->esp += 4u;
}

// 0x402060: void mat4_copy(float *dst, const float *src)
void nat_mat4_copy(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t dst_p = R32(c->esp + 4u);
    uint32_t src_p = R32(c->esp + 8u);
    memcpy(mb + dst_p, mb + src_p, 64);
    c->eax = src_p;
    c->ecx = dst_p;
    c->esp += 4u;
}

// ---- Wave 2 kernels ----

// 0x419c60: void scene_dirty_pos(uint32_t node)
static void scene_dirty_pos_rec(uint8_t *const mb, uint32_t node) {
    for (uint32_t child = R32(node + 0x54u); child; child = R32(child + 0x58u)) {
        uint16_t flags = R16(child + 0x5eu);
        if ((flags & 0x14u) == 0x14u) {
            W16(child + 0x5eu, (uint16_t)(flags & ~0x10u));
            scene_dirty_pos_rec(mb, child);
        }
    }
}

void nat_scene_dirty_pos(CPU *c) {
    uint8_t *const mb = g_mem;
    scene_dirty_pos_rec(mb, R32(c->esp + 4u));
    c->esp += 4u;
}

// 0x419ca0: void scene_dirty(uint32_t node)
static void scene_dirty_rec(uint8_t *const mb, uint32_t node) {
    for (uint32_t child = R32(node + 0x54u); child; child = R32(child + 0x58u)) {
        uint16_t flags = R16(child + 0x5eu);
        uint16_t clr = 0;
        if (flags & 4u) clr |= 0x10u;
        if (flags & 2u) clr |= 0x08u;
        if (clr) {
            W16(child + 0x5eu, (uint16_t)(flags & ~clr));
            scene_dirty_rec(mb, child);
        }
    }
}

void nat_scene_dirty(CPU *c) {
    uint8_t *const mb = g_mem;
    scene_dirty_rec(mb, R32(c->esp + 4u));
    c->esp += 4u;
}

// 0x419be0: void vec3_lerp(float dst[4], const float a[4], const float b[4], float t)
void nat_vec3_lerp(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t dst_p = R32(c->esp + 4u);
    uint32_t a_p   = R32(c->esp + 8u);
    uint32_t b_p   = R32(c->esp + 12u);
    float t = rt_f32(R32(c->esp + 16u));
    float a[3], b[3], r[3];
    uint32_t aw = R32(a_p + 12u);
    memcpy(a, mb + a_p, 12);
    memcpy(b, mb + b_p, 12);
    r[0] = (b[0] - a[0]) * t + a[0];
    r[1] = (b[1] - a[1]) * t + a[1];
    r[2] = (b[2] - a[2]) * t + a[2];
    memcpy(mb + dst_p, r, 12);
    W32(dst_p + 12u, aw);
    c->esp += 4u;
}

// 0x41ac30: float *vec3_normalize(float dst[4], const float src[4])
void nat_vec3_normalize(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t dst_p = R32(c->esp + 4u);
    uint32_t src_p = R32(c->esp + 8u);
    float v[3], r[3];
    uint32_t w = R32(src_p + 12u);
    memcpy(v, mb + src_p, 12);
    float len2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    float scale = 0.0f;
    if (len2 > 0.0f) {
        float len = sqrtf(len2);
        if (len != 0.0f)
            scale = 1.0f / len;
    }
    r[0] = v[0] * scale;
    r[1] = v[1] * scale;
    r[2] = v[2] * scale;
    memcpy(mb + dst_p, r, 12);
    W32(dst_p + 12u, w);
    c->eax = dst_p;
    c->esp += 4u;
}

// 0x574300: float *quat_rotate_vec3(float out[4], const float q[4], const float v[4])
// Exact algebraic match to F_00574300:
//   out.xyz = 2*(dot(v,q.xyz)*q.xyz + qw^2*v - qw*(v x q.xyz)) - v; out.w = v.w
void nat_quat_rotate_vec3(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t out_p = R32(c->esp + 4u);
    uint32_t q_p   = R32(c->esp + 8u);
    uint32_t v_p   = R32(c->esp + 12u);

    float q[4], v[3], r[3];
    uint32_t vw = R32(v_p + 12u);
    memcpy(q, mb + q_p, 16);
    memcpy(v, mb + v_p, 12);

    float qx = q[0], qy = q[1], qz = q[2], qw = q[3];
    float vx = v[0], vy = v[1], vz = v[2];
    float qw2 = qw * qw;
    float dot = vx * qx + vy * qy + vz * qz;
    float cx  = vy * qz - vz * qy;
    float cy  = vz * qx - vx * qz;
    float cz  = vx * qy - vy * qx;

    r[0] = 2.0f * (dot * qx + qw2 * vx - qw * cx) - vx;
    r[1] = 2.0f * (dot * qy + qw2 * vy - qw * cy) - vy;
    r[2] = 2.0f * (dot * qz + qw2 * vz - qw * cz) - vz;
    memcpy(mb + out_p, r, 12);
    W32(out_p + 12u, vw);
    c->eax = out_p;
    c->esp += 4u;
}

// 0x421d70: float *quat_slerp(float out[4], const float q1[4], const float q2[4], float t)
void nat_quat_slerp(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t out_p = R32(c->esp + 4u);
    uint32_t q1_p  = R32(c->esp + 8u);
    uint32_t q2_p  = R32(c->esp + 12u);
    float t = rt_f32(R32(c->esp + 16u));

    float q1[4], q2[4], r[4];
    memcpy(q1, mb + q1_p, 16);
    memcpy(q2, mb + q2_p, 16);

    float cosom = q1[0] * q2[0] + q1[2] * q2[2] + q1[1] * q2[1] + q2[3] * q1[3];
    int neg = 0;
    if (cosom < 0.0f) {
        cosom = -cosom;
        neg = 1;
    }

    float eps = rt_f32(R32(0x5b79ccu));
    float s0, s1;
    if (1.0f - cosom > eps) {
        float s2 = 1.0f - cosom * cosom;
        float sinom = (s2 > 0.0f) ? sqrtf(s2) : 0.0f;
        float omega = atan2f(sinom, cosom);
        float inv_sin = 1.0f / sinf(omega);
        s0 = sinf((1.0f - t) * omega) * inv_sin;
        s1 = sinf(t * omega) * inv_sin;
    } else {
        s0 = 1.0f - t;
        s1 = t;
    }
    if (neg) s1 = -s1;

    r[0] = s0 * q1[0] + s1 * q2[0];
    r[1] = s0 * q1[1] + s1 * q2[1];
    r[2] = s0 * q1[2] + s1 * q2[2];
    r[3] = s0 * q1[3] + s1 * q2[3];
    memcpy(mb + out_p, r, 16);
    c->eax = out_p;
    c->esp += 4u;
}

// 0x41e880: int seg_aabb(float seg[8], const float box[8], float *out_pt)
void nat_seg_aabb(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t seg_p = R32(c->esp + 4u);
    uint32_t box_p = R32(c->esp + 8u);
    uint32_t out_p = R32(c->esp + 12u);

    W32(seg_p + 0x1cu, 0u);
    W32(seg_p + 0x0cu, 0u);

    float p0[3], p1[3], dir[3], bmin[3], bmax[3], t;
    memcpy(p0,   mb + seg_p, 12);
    memcpy(p1,   mb + seg_p + 16u, 12);
    memcpy(bmin, mb + box_p, 12);
    memcpy(bmax, mb + box_p + 16u, 12);
    dir[0] = p1[0] - p0[0];
    dir[1] = p1[1] - p0[1];
    dir[2] = p1[2] - p0[2];

    float eps = rt_f32(R32(0x5b79ccu));
    float one = rt_f32(R32(0x5b729cu));
    if (ray_aabb_impl(p0, dir, bmin, bmax, eps, one, &t) && t <= one) {
        if (out_p) {
            float r[3];
            r[0] = dir[0] * t + p0[0];
            r[1] = dir[1] * t + p0[1];
            r[2] = dir[2] * t + p0[2];
            memcpy(mb + out_p, r, 12);
            W32(out_p + 12u, 0u);
        }
        c->eax = 1;
    } else {
        c->eax = 0;
    }
    c->esp += 4u;
}

// 0x41ee50: int aabb_seg_hit(float seg[8], const float box[8])
void nat_aabb_seg_hit(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t seg_p = R32(c->esp + 4u);
    uint32_t box_p = R32(c->esp + 8u);

    float p0[3], bmin[3], bmax[3];
    memcpy(p0,   mb + seg_p, 12);
    memcpy(bmin, mb + box_p, 12);
    memcpy(bmax, mb + box_p + 16u, 12);

    if (point_in_aabb_impl(bmin, bmax, p0)) {
        c->eax = 1;
        c->esp += 4u;
        return;
    }

    W32(seg_p + 0x1cu, 0u);
    W32(seg_p + 0x0cu, 0u);
    float p1[3], dir[3], t;
    memcpy(p1, mb + seg_p + 16u, 12);
    dir[0] = p1[0] - p0[0];
    dir[1] = p1[1] - p0[1];
    dir[2] = p1[2] - p0[2];

    float eps = rt_f32(R32(0x5b79ccu));
    float one = rt_f32(R32(0x5b729cu));
    c->eax = (uint32_t)(ray_aabb_impl(p0, dir, bmin, bmax, eps, one, &t) && t <= one);
    c->esp += 4u;
}

// 0x41d7b0: void bvh_seg_traverse(uint32_t node, uint32_t seg)
// BVH node layout: +0x00 max[3], +0x0c child_count, +0x10 min[3], +0x20 payload, +0x28 child_offs[]
static void bvh_seg_traverse_rec(CPU *c, uint8_t *const mb, uint32_t node, uint32_t seg,
                                 const float p0[3], const float dir[3], float eps, float one) {
    float bmax[3], bmin[3];
    memcpy(bmax, mb + node, 12);
    memcpy(bmin, mb + node + 0x10u, 12);

    int hit = point_in_aabb_impl(bmin, bmax, p0);
    if (!hit) {
        W32(seg + 0x1cu, 0u);
        W32(seg + 0x0cu, 0u);
        float t;
        hit = ray_aabb_impl(p0, dir, bmin, bmax, eps, one, &t) && t <= one;
    }
    if (!hit)
        return;

    // Call F_00420c40(node + 0x20, seg)
    uint32_t esp = c->esp;
    esp -= 4u; W32(esp, seg);
    esp -= 4u; W32(esp, node + 0x20u);
    esp -= 4u; W32(esp, 0x41d817u);
    c->esp = esp;
    F_00420c40(c);
    c->esp += 8u;

    int32_t count = (int32_t)R32(node + 0x0cu);
    for (int32_t i = 0; i < count; i++) {
        uint32_t child = node + R32(node + 0x28u + (uint32_t)i * 4u);
        bvh_seg_traverse_rec(c, mb, child, seg, p0, dir, eps, one);
    }
}

void nat_bvh_seg_traverse(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t node = R32(c->esp + 4u);
    uint32_t seg  = R32(c->esp + 8u);
    float p0[3], p1[3], dir[3];
    memcpy(p0, mb + seg, 12);
    memcpy(p1, mb + seg + 16u, 12);
    dir[0] = p1[0] - p0[0];
    dir[1] = p1[1] - p0[1];
    dir[2] = p1[2] - p0[2];
    float eps = rt_f32(R32(0x5b79ccu));
    float one = rt_f32(R32(0x5b729cu));
    bvh_seg_traverse_rec(c, mb, node, seg, p0, dir, eps, one);
    c->esp += 4u;
}

// 0x422e40: int aabb_frustum_cull(const float box_min[3], const float box_max[3])
// Transforms 8 AABB corners by the 4x4 matrix at 0xed8450 and tests against
// clip planes |x|<=|w|, |y|<=|w|, |z|<=|w|. Returns 1 if all 8 corners lie outside one plane.
void nat_aabb_frustum_cull(CPU *c) {
    uint8_t *const mb = g_mem;
    uint32_t min_p = R32(c->esp + 4u);
    uint32_t max_p = R32(c->esp + 8u);

    float m[16], bmin[3], bmax[3], base[3];
    memcpy(m, mb + 0xed8450u, 64);
    memcpy(bmin, mb + min_p, 12);
    memcpy(bmax, mb + max_p, 12);
    memcpy(base, mb + 0x6112f0u, 12);
    float w_scale = rt_f32(R32(0x61135cu));

    float dx = bmax[0] - bmin[0];
    float dy = bmax[1] - bmin[1];
    float dz = bmax[2] - bmin[2];
    float t0 = w_scale * m[12], t1 = w_scale * m[13], t2 = w_scale * m[14], t3 = w_scale * m[15];

    uint32_t out_and = 0xfffu;
    uint32_t last_code = 0;
    for (uint32_t i = 0; i < 8u; i++) {
        float px = ((i & 1u) ? dx : base[0]) + bmin[0];
        float py = ((i & 2u) ? dy : base[1]) + bmin[1];
        float pz = ((i & 4u) ? dz : base[2]) + bmin[2];
        float cx = px * m[0] + py * m[4] + pz * m[8]  + t0;
        float cy = px * m[1] + py * m[5] + pz * m[9]  + t1;
        float cz = px * m[2] + py * m[6] + pz * m[10] + t2;
        float cw = px * m[3] + py * m[7] + pz * m[11] + t3;
        float aw = fabsf(cw);
        uint32_t code = 0;
        if (cx >  aw) code |= 1u;
        if (cx < -aw) code |= 2u;
        if (cy >  aw) code |= 4u;
        if (cy < -aw) code |= 8u;
        if (cz >  aw) code |= 16u;
        if (cz < -aw) code |= 32u;
        out_and &= code;
        last_code = code;
        if ((out_and & 0x3fu) == 0u) break;
    }
    W32(0xf28b30u, last_code);
    c->eax = (out_and & 0x3fu) ? 1u : 0u;
    c->esp += 4u;
}
