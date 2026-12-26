#include "collision_native.h"
#include <math.h>
#include <string.h>

static inline uint32_t word(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline float scalar(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }

static inline void normalize(float out[3], const float in[3]) {
    float len2 = in[0] * in[0] + in[1] * in[1] + in[2] * in[2];
    float inv = len2 > 0.0f ? 1.0f / sqrtf(len2) : 0.0f;
    out[0] = inv * in[0];
    out[1] = inv * in[1];
    out[2] = inv * in[2];
}

static inline int node_hit(const uint8_t *p, const float s[5]) {
    float bmax[3], bmin[3];
    memcpy(bmax, p, 12);
    memcpy(bmin, p + 16, 12);
    float r = s[4];
    if (bmax[0] + r < s[0] || bmax[1] + r < s[1] || bmax[2] + r < s[2]) return 0;
    if (s[0] < bmin[0] - r || s[1] < bmin[1] - r || s[2] < bmin[2] - r) return 0;
    return 1;
}

static int polygon_hit(const uint8_t *p, unsigned n, Sh4CollisionQuery *q) {
    float first[3], second[3], third[3];
    memcpy(first,  p,      12);
    memcpy(second, p + 16, 12);
    memcpy(third,  p + 32, 12);
    float a[3] = { first[0] - second[0], first[1] - second[1], first[2] - second[2] };
    float bx = third[0] - second[0], by = third[1] - second[1], bz = third[2] - second[2];
    float raw[3] = {
        by * a[2] - bz * a[1],
        bz * a[0] - a[2] * bx,
        a[1] * bx - by * a[0]
    };
    float normal[3];
    normalize(normal, raw);
    float plane = -(normal[0] * first[0] + normal[1] * first[1] + normal[2] * first[2]);
    float dist = plane + normal[0] * q->sphere[0] + normal[1] * q->sphere[1] + normal[2] * q->sphere[2];
    float distance = dist < 0.0f ? -dist : dist;
    if (distance > q->sphere[4]) return 0;

    float projected[3] = {
        q->sphere[0] - normal[0] * dist,
        q->sphere[1] - normal[1] * dist,
        q->sphere[2] - normal[2] * dist
    };
    q->sphere[3] = 1.0f;
    float radius2 = q->sphere[4] * q->sphere[4] - distance * distance;
    unsigned inside = 0;
    for (unsigned i = 0; i < n; i++) {
        float v[3], nxt[3];
        memcpy(v,   p + i * 16u, 12);
        memcpy(nxt, p + ((i + 1u == n) ? 0u : (i + 1u) * 16u), 12);
        float s[3]    = { projected[0] - v[0], projected[1] - v[1], projected[2] - v[2] };
        float edge[3] = { nxt[0] - v[0],       nxt[1] - v[1],       nxt[2] - v[2] };
        float ds = s[0] * s[0] + s[1] * s[1] + s[2] * s[2];
        if (ds < radius2) return 1;
        float cx = edge[1] * s[2] - edge[2] * s[1];
        float cy = edge[2] * s[0] - edge[0] * s[2];
        float cz = edge[0] * s[1] - edge[1] * s[0];
        float side = cx * raw[0] + cy * raw[1] + cz * raw[2];
        if (side <= -1e-5f) {
            float len2 = edge[0] * edge[0] + edge[1] * edge[1] + edge[2] * edge[2];
            float inv = len2 > 0.0f ? 1.0f / sqrtf(len2) : 0.0f;
            float along = (edge[0] * s[0] + edge[1] * s[1] + edge[2] * s[2]) * inv;
            float along2 = along * along;
            if (ds - along2 > radius2) return 0;
            if (along >= 1e-5f && along2 <= len2) return 1;
        } else {
            ++inside;
        }
    }
    return inside == n;
}

static int polygons(const Sh4CollisionView *v, uint32_t poly, int32_t count, Sh4CollisionQuery *q) {
    float r = q->sphere[4];
    float lo[3] = { q->sphere[0] - r, q->sphere[1] - r, q->sphere[2] - r };
    float hi[3] = { q->sphere[0] + r, q->sphere[1] + r, q->sphere[2] + r };
    const uint32_t size = v->size;
    const uint8_t *const data = v->data;
    for (int32_t i = 0; i < count; i++) {
        if (++q->polygons > 1000000 || poly + 48u > size) return 0;
        const uint8_t *p = data + poly;
        unsigned physical = p[12], n = (p[13] & 1) ? 3u : physical;
        if (physical < 3u || n < 3u || poly + physical * 16u > size) return 0;
        float mn0 = hi[0], mn1 = hi[1], mn2 = hi[2];
        float mx0 = lo[0], mx1 = lo[1], mx2 = lo[2];
        for (unsigned j = 0; j < n; j++) {
            float pt[3];
            memcpy(pt, p + j * 16u, 12);
            if (pt[0] <= mn0) mn0 = pt[0];
            if (mx0 <= pt[0]) mx0 = pt[0];
            if (pt[1] <= mn1) mn1 = pt[1];
            if (mx1 <= pt[1]) mx1 = pt[1];
            if (pt[2] <= mn2) mn2 = pt[2];
            if (mx2 <= pt[2]) mx2 = pt[2];
        }
        int reject =
            fabsf(mn0 - hi[0]) <= 1e-5f || fabsf(mx0 - lo[0]) <= 1e-5f ||
            fabsf(mn1 - hi[1]) <= 1e-5f || fabsf(mx1 - lo[1]) <= 1e-5f ||
            fabsf(mn2 - hi[2]) <= 1e-5f || fabsf(mx2 - lo[2]) <= 1e-5f;
        if (!reject && polygon_hit(p, n, q) && q->count < SH4_COLLISION_CAP)
            q->polygon[q->count++] = poly;
        poly += physical * 16u;
    }
    return 1;
}

int sh4_collision_polygons(const Sh4CollisionView *v, uint32_t poly,
                           int32_t count, Sh4CollisionQuery *q) {
    q->nodes = q->polygons = 0;
    if (q->count > SH4_COLLISION_CAP || count > 1000000) return 0;
    return polygons(v, poly, count, q);
}

int sh4_collision_sphere(const Sh4CollisionView *v, Sh4CollisionQuery *q) {
    struct Frame { uint32_t node, next; } stack[128];
    unsigned depth = 0;
    uint32_t node = v->root;
    q->nodes = q->polygons = 0;
    if (q->count > SH4_COLLISION_CAP) return 0;
    const uint32_t size = v->size;
    const uint8_t *const data = v->data;
    for (;;) {
        if (++q->nodes > 65536 || node + 40u > size) return 0;
        const uint8_t *p = data + node;
        if (node_hit(p, q->sphere)) {
            const uint8_t *h = p + 32;
            if (!polygons(v, node + 32u + word(h + 4), (int32_t)word(h), q)) return 0;
            int32_t n = (int32_t)word(p + 12);
            if (n > 0) {
                if (n > 65536 || node + 40u + (uint32_t)n * 4u > size || depth == 128) return 0;
                stack[depth++] = (struct Frame){ node, 1 };
                node += word(p + 40);
                continue;
            }
        }
        while (depth) {
            struct Frame *f = stack + depth - 1;
            uint32_t n = word(data + f->node + 12);
            if (f->next < n) {
                node = f->node + word(data + f->node + 40 + 4 * f->next++);
                break;
            }
            --depth;
        }
        if (!depth) return 1;
    }
}
