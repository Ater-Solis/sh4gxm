#include "collision_segment.h"
#include <math.h>
#include <string.h>

static inline float scalar(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
static inline float dot(const float a[3], const float b[3]) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
static inline void cross(float r[3], const float a[3], const float b[3]) {
    r[0] = b[2] * a[1] - a[2] * b[1];
    r[1] = a[2] * b[0] - b[2] * a[0];
    r[2] = a[0] * b[1] - b[0] * a[1];
}

static int plane_compatible(const uint8_t *p, unsigned physical, const float ray[8], unsigned nearest) {
    if (!nearest) return 1;
    if (!physical || (p[physical * 16 - 3] & 4)) return 0;
    float p0[3], p1[3], p2[3], a[3], b[3], raw[3], normal[3];
    memcpy(p0, p, 12);
    memcpy(p1, p + 16, 12);
    memcpy(p2, p + 32, 12);
    for (unsigned k = 0; k < 3; k++) {
        a[k] = p0[k] - p1[k];
        b[k] = p2[k] - p1[k];
    }
    raw[0] = b[1] * a[2] - b[2] * a[1];
    raw[1] = b[2] * a[0] - a[2] * b[0];
    raw[2] = b[0] * a[1] - b[1] * a[0];
    float len2 = raw[0] * raw[0] + raw[1] * raw[1] + raw[2] * raw[2];
    float inv = len2 > 0.0f ? 1.0f / sqrtf(len2) : 0.0f;
    normal[0] = inv * raw[0];
    normal[1] = inv * raw[1];
    normal[2] = inv * raw[2];
    float d = -(normal[0] * p0[0] + normal[1] * p0[1] + normal[2] * p0[2]);
    float facing = normal[0] * ray[0] + normal[1] * ray[1] + normal[2] * ray[2] + d;
    const float epsilon = 0x1.4f8b58p-17f;
    if (nearest == 1 ? facing < -epsilon : facing >= -epsilon) return 1;
    int side[2];
    for (unsigned i = 0; i < 2; i++) {
        const float *v = ray + i * 4;
        float dist = normal[0] * v[0] + normal[1] * v[1] + normal[2] * v[2] + d;
        side[i] = dist < -epsilon ? -1 : dist <= epsilon ? 0 : 1;
    }
    return side[0] != 0 && side[0] != side[1];
}

static inline int triangle(const float ray[8], const float direction[3],
                           const uint8_t *v0p, const uint8_t *v1p, const uint8_t *v2p) {
    float v0[3], v1[3], v2[3], a[3], b[3], p[3], s[3], q[3];
    memcpy(v0, v0p, 12);
    memcpy(v1, v1p, 12);
    memcpy(v2, v2p, 12);
    a[0] = v1[0] - v0[0]; a[1] = v1[1] - v0[1]; a[2] = v1[2] - v0[2];
    b[0] = v2[0] - v0[0]; b[1] = v2[1] - v0[1]; b[2] = v2[2] - v0[2];
    cross(p, direction, b);
    float det = dot(a, p);
    if (fabsf(det) < 0x1.4f8b58p-17f) return 0;
    float inv = 1.0f / det;
    s[0] = ray[0] - v0[0]; s[1] = ray[1] - v0[1]; s[2] = ray[2] - v0[2];
    float u = dot(s, p) * inv;
    if (u < 0.0f || u > 1.0f) return 0;
    cross(q, s, a);
    float v = dot(direction, q) * inv;
    if (v < 0.0f || v + u > 1.0f) return 0;
    float t = dot(b, q) * inv;
    return t >= 0.0f && t <= 1.0f;
}

int sh4_segment_polygons(const Sh4SegmentView *v, Sh4SegmentQuery *q) {
    if (v->count > 65536 || v->nearest > 2) return 0;
    float direction[3];
    direction[0] = q->ray[4] - q->ray[0];
    direction[1] = q->ray[5] - q->ray[1];
    direction[2] = q->ray[6] - q->ray[2];
    q->count = q->polygons = q->triangles = 0;
    uint32_t p = v->polygons;
    const uint32_t size = v->size;
    const uint8_t *const data = v->data;
    for (uint32_t i = 0; i < v->count; i++) {
        if (p + 16u > size) return 0;
        const uint8_t *poly = data + p;
        unsigned physical = poly[12], n = (poly[13] & 1) ? 3u : physical;
        unsigned bytes = (physical > n ? physical : n) * 16u;
        if (p + bytes > size) return 0;
        q->polygons++;
        if (n >= 3u) {
            q->ray[3] = q->ray[7] = 0.0f;
            for (unsigned j = 1; j < n - 1u; j++) {
                q->triangles++;
                if (triangle(q->ray, direction, poly, poly + j * 16u, poly + (j + 1u) * 16u)) {
                    if (!plane_compatible(poly, physical, q->ray, v->nearest)) return 0;
                    if (q->count == SH4_SEGMENT_CAP) return 0;
                    q->polygon[q->count++] = p;
                    break;
                }
            }
        }
        p += physical * 16u;
    }
    return 1;
}
