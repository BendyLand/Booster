/*
 * bqvm_vec.c - Scalar helpers and 2D/3D/4D vector operations
 */

#include "bqvm_internal.h"

/* -------------------------------------------------------------------------
 * Scalar Helpers
 * ------------------------------------------------------------------------- */
BQVM_API double bqvm_deg_to_rad(double deg) {
    return deg * (BQVM_PI / 180.0);
}

BQVM_API double bqvm_rad_to_deg(double rad) {
    return rad * (180.0 / BQVM_PI);
}

BQVM_API bool bqvm_approx_eq(double a, double b, double eps) {
    return fabs(a - b) <= eps;
}

/* -------------------------------------------------------------------------
 * Vector Constructors & Conversions
 * ------------------------------------------------------------------------- */
BQVM_API bqvm_vec2_t bqvm_vec2(double x, double y) {
    bqvm_vec2_t r;
    r.x = x;
    r.y = y;
    return r;
}

BQVM_API bqvm_vec3_t bqvm_vec3(double x, double y, double z) {
    bqvm_vec3_t r;
    r.x = x;
    r.y = y;
    r.z = z;
    return r;
}

BQVM_API bqvm_vec4_t bqvm_vec4(double x, double y, double z, double w) {
    bqvm_vec4_t r;
    r.x = x;
    r.y = y;
    r.z = z;
    r.w = w;
    return r;
}

BQVM_API bqvm_vec2_t bqvm_vec2_zero(void) {
    return bqvm_vec2(0.0, 0.0);
}

BQVM_API bqvm_vec3_t bqvm_vec3_zero(void) {
    return bqvm_vec3(0.0, 0.0, 0.0);
}

BQVM_API bqvm_vec4_t bqvm_vec4_zero(void) {
    return bqvm_vec4(0.0, 0.0, 0.0, 0.0);
}

BQVM_API bqvm_vec4_t bqvm_vec4_from_vec3(bqvm_vec3_t v, double w) {
    return bqvm_vec4(v.x, v.y, v.z, w);
}

BQVM_API bqvm_vec3_t bqvm_vec3_xyz(bqvm_vec4_t v) {
    return bqvm_vec3(v.x, v.y, v.z);
}

BQVM_API bqvm_vec3_t bqvm_vec3_from_vec4(bqvm_vec4_t v) {
    if (fabs(v.w) > BQVM_SINGULAR_EPSILON) {
        double inv_w = 1.0 / v.w;
        return bqvm_vec3(v.x * inv_w, v.y * inv_w, v.z * inv_w);
    }
    return bqvm_vec3(v.x, v.y, v.z);
}

/* -------------------------------------------------------------------------
 * 2D Vector Operations
 * ------------------------------------------------------------------------- */
BQVM_API bqvm_vec2_t bqvm_vec2_add(bqvm_vec2_t a, bqvm_vec2_t b) {
    return bqvm_vec2(a.x + b.x, a.y + b.y);
}

BQVM_API bqvm_vec2_t bqvm_vec2_sub(bqvm_vec2_t a, bqvm_vec2_t b) {
    return bqvm_vec2(a.x - b.x, a.y - b.y);
}

BQVM_API bqvm_vec2_t bqvm_vec2_neg(bqvm_vec2_t v) {
    return bqvm_vec2(-v.x, -v.y);
}

BQVM_API bqvm_vec2_t bqvm_vec2_scale(bqvm_vec2_t v, double s) {
    return bqvm_vec2(v.x * s, v.y * s);
}

BQVM_API bqvm_vec2_t bqvm_vec2_hadamard(bqvm_vec2_t a, bqvm_vec2_t b) {
    return bqvm_vec2(a.x * b.x, a.y * b.y);
}

BQVM_API double bqvm_vec2_dot(bqvm_vec2_t a, bqvm_vec2_t b) {
    return a.x * b.x + a.y * b.y;
}

BQVM_API double bqvm_vec2_cross(bqvm_vec2_t a, bqvm_vec2_t b) {
    return a.x * b.y - a.y * b.x;
}

BQVM_API bqvm_vec2_t bqvm_vec2_perp(bqvm_vec2_t v) {
    return bqvm_vec2(-v.y, v.x);
}

BQVM_API double bqvm_vec2_len_sq(bqvm_vec2_t v) {
    return v.x * v.x + v.y * v.y;
}

BQVM_API double bqvm_vec2_len(bqvm_vec2_t v) {
    return sqrt(bqvm_vec2_len_sq(v));
}

BQVM_API double bqvm_vec2_dist(bqvm_vec2_t a, bqvm_vec2_t b) {
    return bqvm_vec2_len(bqvm_vec2_sub(a, b));
}

BQVM_API bool bqvm_vec2_normalize_checked(bqvm_vec2_t v, bqvm_vec2_t *out) {
    double l = bqvm_vec2_len(v);
    if (!out) return false;
    if (l <= BQVM_SINGULAR_EPSILON) {
        *out = bqvm_vec2_zero();
        return false;
    }
    *out = bqvm_vec2_scale(v, 1.0 / l);
    return true;
}

BQVM_API bqvm_vec2_t bqvm_vec2_normalize(bqvm_vec2_t v) {
    bqvm_vec2_t out;
    (void)bqvm_vec2_normalize_checked(v, &out);
    return out;
}

BQVM_API bqvm_vec2_t bqvm_vec2_lerp(bqvm_vec2_t a, bqvm_vec2_t b, double t) {
    return bqvm_vec2(
        bqvm_lerp_double(a.x, b.x, t),
        bqvm_lerp_double(a.y, b.y, t));
}

BQVM_API bqvm_vec2_t bqvm_vec2_reflect(bqvm_vec2_t v, bqvm_vec2_t normal) {
    double nsq = bqvm_vec2_len_sq(normal);
    if (nsq <= BQVM_SINGULAR_EPSILON * BQVM_SINGULAR_EPSILON) {
        return v;
    }
    return bqvm_vec2_sub(v, bqvm_vec2_scale(normal, 2.0 * bqvm_vec2_dot(v, normal) / nsq));
}

BQVM_API bqvm_vec2_t bqvm_vec2_project(bqvm_vec2_t v, bqvm_vec2_t onto) {
    double dsq = bqvm_vec2_len_sq(onto);
    if (dsq <= BQVM_SINGULAR_EPSILON * BQVM_SINGULAR_EPSILON) {
        return bqvm_vec2_zero();
    }
    return bqvm_vec2_scale(onto, bqvm_vec2_dot(v, onto) / dsq);
}

BQVM_API bool bqvm_vec2_approx_eq(bqvm_vec2_t a, bqvm_vec2_t b, double eps) {
    return fabs(a.x - b.x) <= eps && fabs(a.y - b.y) <= eps;
}

/* -------------------------------------------------------------------------
 * 3D Vector Operations
 * ------------------------------------------------------------------------- */
BQVM_API bqvm_vec3_t bqvm_vec3_add(bqvm_vec3_t a, bqvm_vec3_t b) {
    return bqvm_vec3(a.x + b.x, a.y + b.y, a.z + b.z);
}

BQVM_API bqvm_vec3_t bqvm_vec3_sub(bqvm_vec3_t a, bqvm_vec3_t b) {
    return bqvm_vec3(a.x - b.x, a.y - b.y, a.z - b.z);
}

BQVM_API bqvm_vec3_t bqvm_vec3_neg(bqvm_vec3_t v) {
    return bqvm_vec3(-v.x, -v.y, -v.z);
}

BQVM_API bqvm_vec3_t bqvm_vec3_scale(bqvm_vec3_t v, double s) {
    return bqvm_vec3(v.x * s, v.y * s, v.z * s);
}

BQVM_API bqvm_vec3_t bqvm_vec3_hadamard(bqvm_vec3_t a, bqvm_vec3_t b) {
    return bqvm_vec3(a.x * b.x, a.y * b.y, a.z * b.z);
}

BQVM_API double bqvm_vec3_dot(bqvm_vec3_t a, bqvm_vec3_t b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

BQVM_API bqvm_vec3_t bqvm_vec3_cross(bqvm_vec3_t a, bqvm_vec3_t b) {
    return bqvm_vec3(
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x);
}

BQVM_API double bqvm_vec3_len_sq(bqvm_vec3_t v) {
    return v.x * v.x + v.y * v.y + v.z * v.z;
}

BQVM_API double bqvm_vec3_len(bqvm_vec3_t v) {
    return sqrt(bqvm_vec3_len_sq(v));
}

BQVM_API double bqvm_vec3_dist(bqvm_vec3_t a, bqvm_vec3_t b) {
    return bqvm_vec3_len(bqvm_vec3_sub(a, b));
}

BQVM_API bool bqvm_vec3_normalize_checked(bqvm_vec3_t v, bqvm_vec3_t *out) {
    double l = bqvm_vec3_len(v);
    if (!out) return false;
    if (l <= BQVM_SINGULAR_EPSILON) {
        *out = bqvm_vec3_zero();
        return false;
    }
    *out = bqvm_vec3_scale(v, 1.0 / l);
    return true;
}

BQVM_API bqvm_vec3_t bqvm_vec3_normalize(bqvm_vec3_t v) {
    bqvm_vec3_t out;
    (void)bqvm_vec3_normalize_checked(v, &out);
    return out;
}

BQVM_API bqvm_vec3_t bqvm_vec3_lerp(bqvm_vec3_t a, bqvm_vec3_t b, double t) {
    return bqvm_vec3(
        bqvm_lerp_double(a.x, b.x, t),
        bqvm_lerp_double(a.y, b.y, t),
        bqvm_lerp_double(a.z, b.z, t));
}

BQVM_API bqvm_vec3_t bqvm_vec3_reflect(bqvm_vec3_t v, bqvm_vec3_t normal) {
    double nsq = bqvm_vec3_len_sq(normal);
    if (nsq <= BQVM_SINGULAR_EPSILON * BQVM_SINGULAR_EPSILON) {
        return v;
    }
    return bqvm_vec3_sub(v, bqvm_vec3_scale(normal, 2.0 * bqvm_vec3_dot(v, normal) / nsq));
}

BQVM_API bqvm_vec3_t bqvm_vec3_project(bqvm_vec3_t v, bqvm_vec3_t onto) {
    double dsq = bqvm_vec3_len_sq(onto);
    if (dsq <= BQVM_SINGULAR_EPSILON * BQVM_SINGULAR_EPSILON) {
        return bqvm_vec3_zero();
    }
    return bqvm_vec3_scale(onto, bqvm_vec3_dot(v, onto) / dsq);
}

BQVM_API bool bqvm_vec3_approx_eq(bqvm_vec3_t a, bqvm_vec3_t b, double eps) {
    return fabs(a.x - b.x) <= eps && fabs(a.y - b.y) <= eps && fabs(a.z - b.z) <= eps;
}

/* -------------------------------------------------------------------------
 * 4D Vector Operations
 * ------------------------------------------------------------------------- */
BQVM_API bqvm_vec4_t bqvm_vec4_add(bqvm_vec4_t a, bqvm_vec4_t b) {
    return bqvm_vec4(a.x + b.x, a.y + b.y, a.z + b.z, a.w + b.w);
}

BQVM_API bqvm_vec4_t bqvm_vec4_sub(bqvm_vec4_t a, bqvm_vec4_t b) {
    return bqvm_vec4(a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w);
}

BQVM_API bqvm_vec4_t bqvm_vec4_neg(bqvm_vec4_t v) {
    return bqvm_vec4(-v.x, -v.y, -v.z, -v.w);
}

BQVM_API bqvm_vec4_t bqvm_vec4_scale(bqvm_vec4_t v, double s) {
    return bqvm_vec4(v.x * s, v.y * s, v.z * s, v.w * s);
}

BQVM_API bqvm_vec4_t bqvm_vec4_hadamard(bqvm_vec4_t a, bqvm_vec4_t b) {
    return bqvm_vec4(a.x * b.x, a.y * b.y, a.z * b.z, a.w * b.w);
}

BQVM_API double bqvm_vec4_dot(bqvm_vec4_t a, bqvm_vec4_t b) {
    return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
}

BQVM_API double bqvm_vec4_len_sq(bqvm_vec4_t v) {
    return v.x * v.x + v.y * v.y + v.z * v.z + v.w * v.w;
}

BQVM_API double bqvm_vec4_len(bqvm_vec4_t v) {
    return sqrt(bqvm_vec4_len_sq(v));
}

BQVM_API double bqvm_vec4_dist(bqvm_vec4_t a, bqvm_vec4_t b) {
    return bqvm_vec4_len(bqvm_vec4_sub(a, b));
}

BQVM_API bool bqvm_vec4_normalize_checked(bqvm_vec4_t v, bqvm_vec4_t *out) {
    double l = bqvm_vec4_len(v);
    if (!out) return false;
    if (l <= BQVM_SINGULAR_EPSILON) {
        *out = bqvm_vec4_zero();
        return false;
    }
    *out = bqvm_vec4_scale(v, 1.0 / l);
    return true;
}

BQVM_API bqvm_vec4_t bqvm_vec4_normalize(bqvm_vec4_t v) {
    bqvm_vec4_t out;
    (void)bqvm_vec4_normalize_checked(v, &out);
    return out;
}

BQVM_API bqvm_vec4_t bqvm_vec4_lerp(bqvm_vec4_t a, bqvm_vec4_t b, double t) {
    return bqvm_vec4(
        bqvm_lerp_double(a.x, b.x, t),
        bqvm_lerp_double(a.y, b.y, t),
        bqvm_lerp_double(a.z, b.z, t),
        bqvm_lerp_double(a.w, b.w, t));
}

BQVM_API bqvm_vec4_t bqvm_vec4_reflect(bqvm_vec4_t v, bqvm_vec4_t normal) {
    double nsq = bqvm_vec4_len_sq(normal);
    if (nsq <= BQVM_SINGULAR_EPSILON * BQVM_SINGULAR_EPSILON) {
        return v;
    }
    return bqvm_vec4_sub(v, bqvm_vec4_scale(normal, 2.0 * bqvm_vec4_dot(v, normal) / nsq));
}

BQVM_API bqvm_vec4_t bqvm_vec4_project(bqvm_vec4_t v, bqvm_vec4_t onto) {
    double dsq = bqvm_vec4_len_sq(onto);
    if (dsq <= BQVM_SINGULAR_EPSILON * BQVM_SINGULAR_EPSILON) {
        return bqvm_vec4_zero();
    }
    return bqvm_vec4_scale(onto, bqvm_vec4_dot(v, onto) / dsq);
}

BQVM_API bool bqvm_vec4_approx_eq(bqvm_vec4_t a, bqvm_vec4_t b, double eps) {
    return fabs(a.x - b.x) <= eps && fabs(a.y - b.y) <= eps &&
           fabs(a.z - b.z) <= eps && fabs(a.w - b.w) <= eps;
}
