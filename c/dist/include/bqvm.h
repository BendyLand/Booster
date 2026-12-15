/*
 * single_header/bqvm.h - Single-Header Pure C11 Boost.QVM Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style; link with -lm):
 *     In ONE .c file before including this header:
 *       #define BQVM_IMPLEMENTATION
 *       #include "bqvm.h"
 *     In all other files:
 *       #include "bqvm.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU; link with -lm):
 *       #define BQVM_HEADER_ONLY
 *       #include "bqvm.h"
 */
#ifdef BQVM_HEADER_ONLY
#  ifndef BQVM_STATIC
#    define BQVM_STATIC
#  endif
#  ifndef BQVM_IMPLEMENTATION
#    define BQVM_IMPLEMENTATION
#  endif
#endif

/*
 * bqvm.h - Pure C11 Port of Boost.QVM (Quaternions, Vectors, Matrices)
 *
 * Zero-dependency ISO C11 double-precision value-type linear algebra and 3D
 * transformation library:
 *   1. Scalar Helpers & Constants (`BQVM_PI`, `BQVM_EPSILON`, deg/rad, approx_eq)
 *   2. 2D, 3D, & 4D Vectors (`bqvm_vec2_t`, `bqvm_vec3_t`, `bqvm_vec4_t`):
 *      - Arithmetic, Hadamard product, dot, 2D/3D cross, 2D perp, norm/distance,
 *        safe & checked normalization, lerp, reflection, projection.
 *   3. Row-Major 2x2, 3x3, & 4x4 Matrices (`bqvm_mat2_t`, `bqvm_mat3_t`, `bqvm_mat4_t`):
 *      - Arithmetic, matrix-matrix & matrix-vector multiplication, transpose,
 *        trace, determinant, exact analytical cofactor/adjugate inverse.
 *      - 3D affine & homogeneous transforms (translation, scaling, X/Y/Z &
 *        Rodrigues axis-angle rotations, TRS composition, point/dir transforms).
 *      - Right-handed camera & clip-space projections (`look_at`, `perspective`,
 *        `ortho`).
 *   4. Unit & General Quaternions (`bqvm_quat_t`):
 *      - Hamilton product, conjugate, inverse, norm, optimized vector rotation,
 *        axis-angle, ZYX Euler angles (with gimbal-lock handling), shortest-arc
 *        two-vector construction, Shepperd's 4-branch matrix-to-quaternion
 *        conversion, shortest-arc NLERP & SLERP, rotation equivalence test.
 */

#ifndef BQVM_H_INCLUDED
#define BQVM_H_INCLUDED

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * Linkage & Visibility Macros
 * ------------------------------------------------------------------------- */
#ifndef BQVM_API
#  if defined(BQVM_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BQVM_API static __attribute__((unused))
#    else
#      define BQVM_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BQVM_SHARED_BUILD)
#      define BQVM_API __declspec(dllexport)
#    elif defined(BQVM_SHARED)
#      define BQVM_API __declspec(dllimport)
#    else
#      define BQVM_API
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BQVM_API __attribute__((visibility("default")))
#  else
#    define BQVM_API
#  endif
#endif

/* -------------------------------------------------------------------------
 * Constants & Scalar Helpers
 * ------------------------------------------------------------------------- */
#define BQVM_PI               3.14159265358979323846264338327950288
#define BQVM_EPSILON          1e-12
#define BQVM_SINGULAR_EPSILON 1e-15

BQVM_API double bqvm_deg_to_rad(double deg);
BQVM_API double bqvm_rad_to_deg(double rad);
BQVM_API bool   bqvm_approx_eq(double a, double b, double eps);

/* -------------------------------------------------------------------------
 * Core Value Structs (Vectors, Row-Major Matrices, Quaternion)
 *
 * Matrix layout convention:
 *   All matrices store elements in row-major order `m[row][col]` and operate
 *   on column vectors (`v_out = M * v_in`, so `(M * v)_i = sum_j m[i][j] * v_j`).
 *   Composition `bqvm_mat4_mul(A, B)` produces `A * B`, applying `B` first and
 *   `A` second when multiplying a column vector `(A * B) * v = A * (B * v)`.
 * ------------------------------------------------------------------------- */
typedef struct bqvm_vec2 {
    double x;
    double y;
} bqvm_vec2_t;

typedef struct bqvm_vec3 {
    double x;
    double y;
    double z;
} bqvm_vec3_t;

typedef struct bqvm_vec4 {
    double x;
    double y;
    double z;
    double w;
} bqvm_vec4_t;

typedef struct bqvm_mat2 {
    double m[2][2];
} bqvm_mat2_t;

typedef struct bqvm_mat3 {
    double m[3][3];
} bqvm_mat3_t;

typedef struct bqvm_mat4 {
    double m[4][4];
} bqvm_mat4_t;

typedef struct bqvm_quat {
    double w;
    double x;
    double y;
    double z;
} bqvm_quat_t;

/* =========================================================================
 * 1. Vectors (`bqvm_vec2_t`, `bqvm_vec3_t`, `bqvm_vec4_t`)
 * ========================================================================= */

/* Constructors & Dimension Conversions */
BQVM_API bqvm_vec2_t bqvm_vec2(double x, double y);
BQVM_API bqvm_vec3_t bqvm_vec3(double x, double y, double z);
BQVM_API bqvm_vec4_t bqvm_vec4(double x, double y, double z, double w);

BQVM_API bqvm_vec2_t bqvm_vec2_zero(void);
BQVM_API bqvm_vec3_t bqvm_vec3_zero(void);
BQVM_API bqvm_vec4_t bqvm_vec4_zero(void);

BQVM_API bqvm_vec4_t bqvm_vec4_from_vec3(bqvm_vec3_t v, double w);
/* Drops `w` directly: returns `(v.x, v.y, v.z)` */
BQVM_API bqvm_vec3_t bqvm_vec3_xyz(bqvm_vec4_t v);
/* Homogeneous conversion: divides by `v.w` when `fabs(v.w) > BQVM_SINGULAR_EPSILON`, else returns `(v.x, v.y, v.z)` */
BQVM_API bqvm_vec3_t bqvm_vec3_from_vec4(bqvm_vec4_t v);

/* 2D Vector Operations */
BQVM_API bqvm_vec2_t bqvm_vec2_add(bqvm_vec2_t a, bqvm_vec2_t b);
BQVM_API bqvm_vec2_t bqvm_vec2_sub(bqvm_vec2_t a, bqvm_vec2_t b);
BQVM_API bqvm_vec2_t bqvm_vec2_neg(bqvm_vec2_t v);
BQVM_API bqvm_vec2_t bqvm_vec2_scale(bqvm_vec2_t v, double s);
BQVM_API bqvm_vec2_t bqvm_vec2_hadamard(bqvm_vec2_t a, bqvm_vec2_t b);
BQVM_API double      bqvm_vec2_dot(bqvm_vec2_t a, bqvm_vec2_t b);
BQVM_API double      bqvm_vec2_cross(bqvm_vec2_t a, bqvm_vec2_t b);
BQVM_API bqvm_vec2_t bqvm_vec2_perp(bqvm_vec2_t v);
BQVM_API double      bqvm_vec2_len_sq(bqvm_vec2_t v);
BQVM_API double      bqvm_vec2_len(bqvm_vec2_t v);
BQVM_API double      bqvm_vec2_dist(bqvm_vec2_t a, bqvm_vec2_t b);
BQVM_API bqvm_vec2_t bqvm_vec2_normalize(bqvm_vec2_t v);
BQVM_API bool        bqvm_vec2_normalize_checked(bqvm_vec2_t v, bqvm_vec2_t *out);
BQVM_API bqvm_vec2_t bqvm_vec2_lerp(bqvm_vec2_t a, bqvm_vec2_t b, double t);
BQVM_API bqvm_vec2_t bqvm_vec2_reflect(bqvm_vec2_t v, bqvm_vec2_t normal);
BQVM_API bqvm_vec2_t bqvm_vec2_project(bqvm_vec2_t v, bqvm_vec2_t onto);
BQVM_API bool        bqvm_vec2_approx_eq(bqvm_vec2_t a, bqvm_vec2_t b, double eps);

/* 3D Vector Operations */
BQVM_API bqvm_vec3_t bqvm_vec3_add(bqvm_vec3_t a, bqvm_vec3_t b);
BQVM_API bqvm_vec3_t bqvm_vec3_sub(bqvm_vec3_t a, bqvm_vec3_t b);
BQVM_API bqvm_vec3_t bqvm_vec3_neg(bqvm_vec3_t v);
BQVM_API bqvm_vec3_t bqvm_vec3_scale(bqvm_vec3_t v, double s);
BQVM_API bqvm_vec3_t bqvm_vec3_hadamard(bqvm_vec3_t a, bqvm_vec3_t b);
BQVM_API double      bqvm_vec3_dot(bqvm_vec3_t a, bqvm_vec3_t b);
BQVM_API bqvm_vec3_t bqvm_vec3_cross(bqvm_vec3_t a, bqvm_vec3_t b);
BQVM_API double      bqvm_vec3_len_sq(bqvm_vec3_t v);
BQVM_API double      bqvm_vec3_len(bqvm_vec3_t v);
BQVM_API double      bqvm_vec3_dist(bqvm_vec3_t a, bqvm_vec3_t b);
BQVM_API bqvm_vec3_t bqvm_vec3_normalize(bqvm_vec3_t v);
BQVM_API bool        bqvm_vec3_normalize_checked(bqvm_vec3_t v, bqvm_vec3_t *out);
BQVM_API bqvm_vec3_t bqvm_vec3_lerp(bqvm_vec3_t a, bqvm_vec3_t b, double t);
BQVM_API bqvm_vec3_t bqvm_vec3_reflect(bqvm_vec3_t v, bqvm_vec3_t normal);
BQVM_API bqvm_vec3_t bqvm_vec3_project(bqvm_vec3_t v, bqvm_vec3_t onto);
BQVM_API bool        bqvm_vec3_approx_eq(bqvm_vec3_t a, bqvm_vec3_t b, double eps);

/* 4D Vector Operations */
BQVM_API bqvm_vec4_t bqvm_vec4_add(bqvm_vec4_t a, bqvm_vec4_t b);
BQVM_API bqvm_vec4_t bqvm_vec4_sub(bqvm_vec4_t a, bqvm_vec4_t b);
BQVM_API bqvm_vec4_t bqvm_vec4_neg(bqvm_vec4_t v);
BQVM_API bqvm_vec4_t bqvm_vec4_scale(bqvm_vec4_t v, double s);
BQVM_API bqvm_vec4_t bqvm_vec4_hadamard(bqvm_vec4_t a, bqvm_vec4_t b);
BQVM_API double      bqvm_vec4_dot(bqvm_vec4_t a, bqvm_vec4_t b);
BQVM_API double      bqvm_vec4_len_sq(bqvm_vec4_t v);
BQVM_API double      bqvm_vec4_len(bqvm_vec4_t v);
BQVM_API double      bqvm_vec4_dist(bqvm_vec4_t a, bqvm_vec4_t b);
BQVM_API bqvm_vec4_t bqvm_vec4_normalize(bqvm_vec4_t v);
BQVM_API bool        bqvm_vec4_normalize_checked(bqvm_vec4_t v, bqvm_vec4_t *out);
BQVM_API bqvm_vec4_t bqvm_vec4_lerp(bqvm_vec4_t a, bqvm_vec4_t b, double t);
BQVM_API bqvm_vec4_t bqvm_vec4_reflect(bqvm_vec4_t v, bqvm_vec4_t normal);
BQVM_API bqvm_vec4_t bqvm_vec4_project(bqvm_vec4_t v, bqvm_vec4_t onto);
BQVM_API bool        bqvm_vec4_approx_eq(bqvm_vec4_t a, bqvm_vec4_t b, double eps);

/* =========================================================================
 * 2. Matrices (`bqvm_mat2_t`, `bqvm_mat3_t`, `bqvm_mat4_t`)
 * ========================================================================= */

/* 2x2 Matrix Operations */
BQVM_API bqvm_mat2_t bqvm_mat2_identity(void);
BQVM_API bqvm_mat2_t bqvm_mat2_zero(void);
BQVM_API bqvm_mat2_t bqvm_mat2_from_rows(bqvm_vec2_t r0, bqvm_vec2_t r1);
BQVM_API bqvm_mat2_t bqvm_mat2_from_cols(bqvm_vec2_t c0, bqvm_vec2_t c1);
BQVM_API bqvm_vec2_t bqvm_mat2_row(bqvm_mat2_t m, size_t r);
BQVM_API bqvm_vec2_t bqvm_mat2_col(bqvm_mat2_t m, size_t c);
BQVM_API bqvm_mat2_t bqvm_mat2_add(bqvm_mat2_t a, bqvm_mat2_t b);
BQVM_API bqvm_mat2_t bqvm_mat2_sub(bqvm_mat2_t a, bqvm_mat2_t b);
BQVM_API bqvm_mat2_t bqvm_mat2_scale(bqvm_mat2_t m, double s);
BQVM_API bqvm_mat2_t bqvm_mat2_mul(bqvm_mat2_t a, bqvm_mat2_t b);
BQVM_API bqvm_vec2_t bqvm_mat2_mul_vec(bqvm_mat2_t m, bqvm_vec2_t v);
BQVM_API bqvm_mat2_t bqvm_mat2_transpose(bqvm_mat2_t m);
BQVM_API double      bqvm_mat2_trace(bqvm_mat2_t m);
BQVM_API double      bqvm_mat2_det(bqvm_mat2_t m);
BQVM_API bool        bqvm_mat2_inverse(bqvm_mat2_t m, bqvm_mat2_t *out);
BQVM_API bool        bqvm_mat2_approx_eq(bqvm_mat2_t a, bqvm_mat2_t b, double eps);

/* 3x3 Matrix Operations */
BQVM_API bqvm_mat3_t bqvm_mat3_identity(void);
BQVM_API bqvm_mat3_t bqvm_mat3_zero(void);
BQVM_API bqvm_mat3_t bqvm_mat3_from_rows(bqvm_vec3_t r0, bqvm_vec3_t r1, bqvm_vec3_t r2);
BQVM_API bqvm_mat3_t bqvm_mat3_from_cols(bqvm_vec3_t c0, bqvm_vec3_t c1, bqvm_vec3_t c2);
BQVM_API bqvm_vec3_t bqvm_mat3_row(bqvm_mat3_t m, size_t r);
BQVM_API bqvm_vec3_t bqvm_mat3_col(bqvm_mat3_t m, size_t c);
BQVM_API bqvm_mat3_t bqvm_mat3_add(bqvm_mat3_t a, bqvm_mat3_t b);
BQVM_API bqvm_mat3_t bqvm_mat3_sub(bqvm_mat3_t a, bqvm_mat3_t b);
BQVM_API bqvm_mat3_t bqvm_mat3_scale(bqvm_mat3_t m, double s);
BQVM_API bqvm_mat3_t bqvm_mat3_mul(bqvm_mat3_t a, bqvm_mat3_t b);
BQVM_API bqvm_vec3_t bqvm_mat3_mul_vec(bqvm_mat3_t m, bqvm_vec3_t v);
BQVM_API bqvm_mat3_t bqvm_mat3_transpose(bqvm_mat3_t m);
BQVM_API double      bqvm_mat3_trace(bqvm_mat3_t m);
BQVM_API double      bqvm_mat3_det(bqvm_mat3_t m);
BQVM_API bool        bqvm_mat3_inverse(bqvm_mat3_t m, bqvm_mat3_t *out);
BQVM_API bool        bqvm_mat3_approx_eq(bqvm_mat3_t a, bqvm_mat3_t b, double eps);
BQVM_API bqvm_mat3_t bqvm_mat3_rotation_x(double rad);
BQVM_API bqvm_mat3_t bqvm_mat3_rotation_y(double rad);
BQVM_API bqvm_mat3_t bqvm_mat3_rotation_z(double rad);
BQVM_API bqvm_mat3_t bqvm_mat3_rotation_axis_angle(bqvm_vec3_t axis, double rad);

/* 4x4 Matrix Operations */
BQVM_API bqvm_mat4_t bqvm_mat4_identity(void);
BQVM_API bqvm_mat4_t bqvm_mat4_zero(void);
BQVM_API bqvm_mat4_t bqvm_mat4_from_rows(bqvm_vec4_t r0, bqvm_vec4_t r1, bqvm_vec4_t r2, bqvm_vec4_t r3);
BQVM_API bqvm_mat4_t bqvm_mat4_from_cols(bqvm_vec4_t c0, bqvm_vec4_t c1, bqvm_vec4_t c2, bqvm_vec4_t c3);
BQVM_API bqvm_vec4_t bqvm_mat4_row(bqvm_mat4_t m, size_t r);
BQVM_API bqvm_vec4_t bqvm_mat4_col(bqvm_mat4_t m, size_t c);
BQVM_API bqvm_mat4_t bqvm_mat4_add(bqvm_mat4_t a, bqvm_mat4_t b);
BQVM_API bqvm_mat4_t bqvm_mat4_sub(bqvm_mat4_t a, bqvm_mat4_t b);
BQVM_API bqvm_mat4_t bqvm_mat4_scale(bqvm_mat4_t m, double s);
BQVM_API bqvm_mat4_t bqvm_mat4_mul(bqvm_mat4_t a, bqvm_mat4_t b);
BQVM_API bqvm_vec4_t bqvm_mat4_mul_vec(bqvm_mat4_t m, bqvm_vec4_t v);
BQVM_API bqvm_mat4_t bqvm_mat4_transpose(bqvm_mat4_t m);
BQVM_API double      bqvm_mat4_trace(bqvm_mat4_t m);
BQVM_API double      bqvm_mat4_det(bqvm_mat4_t m);
BQVM_API bool        bqvm_mat4_inverse(bqvm_mat4_t m, bqvm_mat4_t *out);
BQVM_API bool        bqvm_mat4_approx_eq(bqvm_mat4_t a, bqvm_mat4_t b, double eps);

/* 3D Affine, Homogeneous, Camera, & Projection Transforms (Right-Handed) */
BQVM_API bqvm_mat4_t bqvm_mat4_translation(bqvm_vec3_t t);
BQVM_API bqvm_mat4_t bqvm_mat4_scaling(bqvm_vec3_t s);
BQVM_API bqvm_mat4_t bqvm_mat4_rotation_x(double rad);
BQVM_API bqvm_mat4_t bqvm_mat4_rotation_y(double rad);
BQVM_API bqvm_mat4_t bqvm_mat4_rotation_z(double rad);
BQVM_API bqvm_mat4_t bqvm_mat4_rotation_axis_angle(bqvm_vec3_t axis, double rad);
BQVM_API bqvm_mat4_t bqvm_mat4_trs(bqvm_vec3_t translation, bqvm_quat_t rotation, bqvm_vec3_t scale);
BQVM_API bqvm_vec3_t bqvm_mat4_transform_point(bqvm_mat4_t m, bqvm_vec3_t p);
BQVM_API bqvm_vec3_t bqvm_mat4_transform_dir(bqvm_mat4_t m, bqvm_vec3_t d);

BQVM_API bqvm_mat4_t bqvm_mat4_look_at(bqvm_vec3_t eye, bqvm_vec3_t center, bqvm_vec3_t up);
BQVM_API bqvm_mat4_t bqvm_mat4_perspective(double fovy_rad, double aspect, double z_near, double z_far);
BQVM_API bqvm_mat4_t bqvm_mat4_ortho(double left, double right, double bottom, double top, double z_near, double z_far);

/* =========================================================================
 * 3. Quaternions (`bqvm_quat_t`)
 * ========================================================================= */
BQVM_API bqvm_quat_t bqvm_quat(double w, double x, double y, double z);
BQVM_API bqvm_quat_t bqvm_quat_identity(void);

BQVM_API bqvm_quat_t bqvm_quat_from_axis_angle(bqvm_vec3_t axis, double rad);
BQVM_API void        bqvm_quat_to_axis_angle(bqvm_quat_t q, bqvm_vec3_t *out_axis, double *out_rad);

/* Intrinsic Z-Y'-X'' (yaw around Z, pitch around Y', roll around X''; `R = R_z(yaw) * R_y(pitch) * R_x(roll)`) */
BQVM_API bqvm_quat_t bqvm_quat_from_euler_zyx(double yaw_z, double pitch_y, double roll_x);
BQVM_API void        bqvm_quat_to_euler_zyx(bqvm_quat_t q, double *out_yaw_z, double *out_pitch_y, double *out_roll_x);

BQVM_API bqvm_quat_t bqvm_quat_from_two_vectors(bqvm_vec3_t from, bqvm_vec3_t to);

BQVM_API bqvm_quat_t bqvm_quat_conjugate(bqvm_quat_t q);
BQVM_API double      bqvm_quat_dot(bqvm_quat_t a, bqvm_quat_t b);
BQVM_API double      bqvm_quat_norm_sq(bqvm_quat_t q);
BQVM_API double      bqvm_quat_norm(bqvm_quat_t q);
BQVM_API bqvm_quat_t bqvm_quat_normalize(bqvm_quat_t q);
BQVM_API bool        bqvm_quat_normalize_checked(bqvm_quat_t q, bqvm_quat_t *out);
BQVM_API bool        bqvm_quat_inverse(bqvm_quat_t q, bqvm_quat_t *out);

BQVM_API bqvm_quat_t bqvm_quat_mul(bqvm_quat_t a, bqvm_quat_t b);
BQVM_API bqvm_vec3_t bqvm_quat_rotate_vec3(bqvm_quat_t q, bqvm_vec3_t v);

BQVM_API bqvm_mat3_t bqvm_quat_to_mat3(bqvm_quat_t q);
BQVM_API bqvm_mat4_t bqvm_quat_to_mat4(bqvm_quat_t q);
BQVM_API bqvm_quat_t bqvm_quat_from_mat3(bqvm_mat3_t m);

BQVM_API bqvm_quat_t bqvm_quat_nlerp(bqvm_quat_t a, bqvm_quat_t b, double t);
BQVM_API bqvm_quat_t bqvm_quat_slerp(bqvm_quat_t a, bqvm_quat_t b, double t);

BQVM_API bool        bqvm_quat_approx_eq(bqvm_quat_t a, bqvm_quat_t b, double eps);
BQVM_API bool        bqvm_quat_same_rotation(bqvm_quat_t a, bqvm_quat_t b, double eps);

#ifdef __cplusplus
}
#endif

#endif /* BQVM_H_INCLUDED */

#ifdef BQVM_IMPLEMENTATION
#ifndef BQVM_IMPLEMENTATION_INCLUDED
#define BQVM_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BQVM_AMALGAMATED 1

/* --- Begin bqvm_internal.h --- */
/*
 * bqvm_internal.h - Internal scalar utilities for Boost.QVM C11 port
 */

#ifndef BQVM_INTERNAL_H_INCLUDED
#define BQVM_INTERNAL_H_INCLUDED

#include <float.h>
#include <math.h>
#include <string.h>

#ifndef BQVM_INTERNAL
#  if defined(BQVM_AMALGAMATED)
#    if defined(__GNUC__) || defined(__clang__)
#      define BQVM_INTERNAL static __attribute__((unused))
#    else
#      define BQVM_INTERNAL static
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define BQVM_INTERNAL __attribute__((visibility("hidden")))
#  else
#    define BQVM_INTERNAL
#  endif
#endif

static inline double bqvm_clamp_double(double x, double lo, double hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static inline double bqvm_lerp_double(double a, double b, double t) {
    return (1.0 - t) * a + t * b;
}

#endif /* BQVM_INTERNAL_H_INCLUDED */
/* --- End bqvm_internal.h --- */

/* --- Begin bqvm_vec.c --- */
/*
 * bqvm_vec.c - Scalar helpers and 2D/3D/4D vector operations
 */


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
/* --- End bqvm_vec.c --- */

/* --- Begin bqvm_mat.c --- */
/*
 * bqvm_mat.c - Row-major 2x2, 3x3, and 4x4 matrices, analytical inverses,
 *              3D affine transforms, and right-handed camera/projection matrices
 */


/* =========================================================================
 * 2x2 Matrix Operations
 * ========================================================================= */
BQVM_API bqvm_mat2_t bqvm_mat2_zero(void) {
    bqvm_mat2_t r;
    memset(&r, 0, sizeof(r));
    return r;
}

BQVM_API bqvm_mat2_t bqvm_mat2_identity(void) {
    bqvm_mat2_t r = bqvm_mat2_zero();
    r.m[0][0] = 1.0;
    r.m[1][1] = 1.0;
    return r;
}

BQVM_API bqvm_mat2_t bqvm_mat2_from_rows(bqvm_vec2_t r0, bqvm_vec2_t r1) {
    bqvm_mat2_t r;
    r.m[0][0] = r0.x; r.m[0][1] = r0.y;
    r.m[1][0] = r1.x; r.m[1][1] = r1.y;
    return r;
}

BQVM_API bqvm_mat2_t bqvm_mat2_from_cols(bqvm_vec2_t c0, bqvm_vec2_t c1) {
    bqvm_mat2_t r;
    r.m[0][0] = c0.x; r.m[0][1] = c1.x;
    r.m[1][0] = c0.y; r.m[1][1] = c1.y;
    return r;
}

BQVM_API bqvm_vec2_t bqvm_mat2_row(bqvm_mat2_t m, size_t r) {
    if (r >= 2u) return bqvm_vec2_zero();
    return bqvm_vec2(m.m[r][0], m.m[r][1]);
}

BQVM_API bqvm_vec2_t bqvm_mat2_col(bqvm_mat2_t m, size_t c) {
    if (c >= 2u) return bqvm_vec2_zero();
    return bqvm_vec2(m.m[0][c], m.m[1][c]);
}

BQVM_API bqvm_mat2_t bqvm_mat2_add(bqvm_mat2_t a, bqvm_mat2_t b) {
    bqvm_mat2_t r;
    for (size_t i = 0; i < 2u; ++i) {
        for (size_t j = 0; j < 2u; ++j) {
            r.m[i][j] = a.m[i][j] + b.m[i][j];
        }
    }
    return r;
}

BQVM_API bqvm_mat2_t bqvm_mat2_sub(bqvm_mat2_t a, bqvm_mat2_t b) {
    bqvm_mat2_t r;
    for (size_t i = 0; i < 2u; ++i) {
        for (size_t j = 0; j < 2u; ++j) {
            r.m[i][j] = a.m[i][j] - b.m[i][j];
        }
    }
    return r;
}

BQVM_API bqvm_mat2_t bqvm_mat2_scale(bqvm_mat2_t m, double s) {
    bqvm_mat2_t r;
    for (size_t i = 0; i < 2u; ++i) {
        for (size_t j = 0; j < 2u; ++j) {
            r.m[i][j] = m.m[i][j] * s;
        }
    }
    return r;
}

BQVM_API bqvm_mat2_t bqvm_mat2_mul(bqvm_mat2_t a, bqvm_mat2_t b) {
    bqvm_mat2_t r;
    r.m[0][0] = a.m[0][0] * b.m[0][0] + a.m[0][1] * b.m[1][0];
    r.m[0][1] = a.m[0][0] * b.m[0][1] + a.m[0][1] * b.m[1][1];
    r.m[1][0] = a.m[1][0] * b.m[0][0] + a.m[1][1] * b.m[1][0];
    r.m[1][1] = a.m[1][0] * b.m[0][1] + a.m[1][1] * b.m[1][1];
    return r;
}

BQVM_API bqvm_vec2_t bqvm_mat2_mul_vec(bqvm_mat2_t m, bqvm_vec2_t v) {
    return bqvm_vec2(
        m.m[0][0] * v.x + m.m[0][1] * v.y,
        m.m[1][0] * v.x + m.m[1][1] * v.y);
}

BQVM_API bqvm_mat2_t bqvm_mat2_transpose(bqvm_mat2_t m) {
    bqvm_mat2_t r;
    r.m[0][0] = m.m[0][0]; r.m[0][1] = m.m[1][0];
    r.m[1][0] = m.m[0][1]; r.m[1][1] = m.m[1][1];
    return r;
}

BQVM_API double bqvm_mat2_trace(bqvm_mat2_t m) {
    return m.m[0][0] + m.m[1][1];
}

BQVM_API double bqvm_mat2_det(bqvm_mat2_t m) {
    return m.m[0][0] * m.m[1][1] - m.m[0][1] * m.m[1][0];
}

BQVM_API bool bqvm_mat2_inverse(bqvm_mat2_t m, bqvm_mat2_t *out) {
    double det = bqvm_mat2_det(m);
    double inv_det;
    bqvm_mat2_t r;
    if (!out || fabs(det) <= BQVM_SINGULAR_EPSILON) {
        return false;
    }
    inv_det = 1.0 / det;
    r.m[0][0] =  m.m[1][1] * inv_det;
    r.m[0][1] = -m.m[0][1] * inv_det;
    r.m[1][0] = -m.m[1][0] * inv_det;
    r.m[1][1] =  m.m[0][0] * inv_det;
    *out = r;
    return true;
}

BQVM_API bool bqvm_mat2_approx_eq(bqvm_mat2_t a, bqvm_mat2_t b, double eps) {
    for (size_t i = 0; i < 2u; ++i) {
        for (size_t j = 0; j < 2u; ++j) {
            if (fabs(a.m[i][j] - b.m[i][j]) > eps) return false;
        }
    }
    return true;
}

/* =========================================================================
 * 3x3 Matrix Operations
 * ========================================================================= */
BQVM_API bqvm_mat3_t bqvm_mat3_zero(void) {
    bqvm_mat3_t r;
    memset(&r, 0, sizeof(r));
    return r;
}

BQVM_API bqvm_mat3_t bqvm_mat3_identity(void) {
    bqvm_mat3_t r = bqvm_mat3_zero();
    r.m[0][0] = 1.0;
    r.m[1][1] = 1.0;
    r.m[2][2] = 1.0;
    return r;
}

BQVM_API bqvm_mat3_t bqvm_mat3_from_rows(bqvm_vec3_t r0, bqvm_vec3_t r1, bqvm_vec3_t r2) {
    bqvm_mat3_t r;
    r.m[0][0] = r0.x; r.m[0][1] = r0.y; r.m[0][2] = r0.z;
    r.m[1][0] = r1.x; r.m[1][1] = r1.y; r.m[1][2] = r1.z;
    r.m[2][0] = r2.x; r.m[2][1] = r2.y; r.m[2][2] = r2.z;
    return r;
}

BQVM_API bqvm_mat3_t bqvm_mat3_from_cols(bqvm_vec3_t c0, bqvm_vec3_t c1, bqvm_vec3_t c2) {
    bqvm_mat3_t r;
    r.m[0][0] = c0.x; r.m[0][1] = c1.x; r.m[0][2] = c2.x;
    r.m[1][0] = c0.y; r.m[1][1] = c1.y; r.m[1][2] = c2.y;
    r.m[2][0] = c0.z; r.m[2][1] = c1.z; r.m[2][2] = c2.z;
    return r;
}

BQVM_API bqvm_vec3_t bqvm_mat3_row(bqvm_mat3_t m, size_t r) {
    if (r >= 3u) return bqvm_vec3_zero();
    return bqvm_vec3(m.m[r][0], m.m[r][1], m.m[r][2]);
}

BQVM_API bqvm_vec3_t bqvm_mat3_col(bqvm_mat3_t m, size_t c) {
    if (c >= 3u) return bqvm_vec3_zero();
    return bqvm_vec3(m.m[0][c], m.m[1][c], m.m[2][c]);
}

BQVM_API bqvm_mat3_t bqvm_mat3_add(bqvm_mat3_t a, bqvm_mat3_t b) {
    bqvm_mat3_t r;
    for (size_t i = 0; i < 3u; ++i) {
        for (size_t j = 0; j < 3u; ++j) {
            r.m[i][j] = a.m[i][j] + b.m[i][j];
        }
    }
    return r;
}

BQVM_API bqvm_mat3_t bqvm_mat3_sub(bqvm_mat3_t a, bqvm_mat3_t b) {
    bqvm_mat3_t r;
    for (size_t i = 0; i < 3u; ++i) {
        for (size_t j = 0; j < 3u; ++j) {
            r.m[i][j] = a.m[i][j] - b.m[i][j];
        }
    }
    return r;
}

BQVM_API bqvm_mat3_t bqvm_mat3_scale(bqvm_mat3_t m, double s) {
    bqvm_mat3_t r;
    for (size_t i = 0; i < 3u; ++i) {
        for (size_t j = 0; j < 3u; ++j) {
            r.m[i][j] = m.m[i][j] * s;
        }
    }
    return r;
}

BQVM_API bqvm_mat3_t bqvm_mat3_mul(bqvm_mat3_t a, bqvm_mat3_t b) {
    bqvm_mat3_t r;
    for (size_t i = 0; i < 3u; ++i) {
        for (size_t j = 0; j < 3u; ++j) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] +
                        a.m[i][1] * b.m[1][j] +
                        a.m[i][2] * b.m[2][j];
        }
    }
    return r;
}

BQVM_API bqvm_vec3_t bqvm_mat3_mul_vec(bqvm_mat3_t m, bqvm_vec3_t v) {
    return bqvm_vec3(
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z,
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z,
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z);
}

BQVM_API bqvm_mat3_t bqvm_mat3_transpose(bqvm_mat3_t m) {
    bqvm_mat3_t r;
    for (size_t i = 0; i < 3u; ++i) {
        for (size_t j = 0; j < 3u; ++j) {
            r.m[i][j] = m.m[j][i];
        }
    }
    return r;
}

BQVM_API double bqvm_mat3_trace(bqvm_mat3_t m) {
    return m.m[0][0] + m.m[1][1] + m.m[2][2];
}

BQVM_API double bqvm_mat3_det(bqvm_mat3_t m) {
    double c00 = m.m[1][1] * m.m[2][2] - m.m[1][2] * m.m[2][1];
    double c01 = m.m[1][2] * m.m[2][0] - m.m[1][0] * m.m[2][2];
    double c02 = m.m[1][0] * m.m[2][1] - m.m[1][1] * m.m[2][0];
    return m.m[0][0] * c00 + m.m[0][1] * c01 + m.m[0][2] * c02;
}

BQVM_API bool bqvm_mat3_inverse(bqvm_mat3_t m, bqvm_mat3_t *out) {
    double c00 = m.m[1][1] * m.m[2][2] - m.m[1][2] * m.m[2][1];
    double c01 = m.m[1][2] * m.m[2][0] - m.m[1][0] * m.m[2][2];
    double c02 = m.m[1][0] * m.m[2][1] - m.m[1][1] * m.m[2][0];
    double det = m.m[0][0] * c00 + m.m[0][1] * c01 + m.m[0][2] * c02;
    double inv_det;
    bqvm_mat3_t r;

    if (!out || fabs(det) <= BQVM_SINGULAR_EPSILON) {
        return false;
    }

    inv_det = 1.0 / det;
    r.m[0][0] = c00 * inv_det;
    r.m[0][1] = (m.m[0][2] * m.m[2][1] - m.m[0][1] * m.m[2][2]) * inv_det;
    r.m[0][2] = (m.m[0][1] * m.m[1][2] - m.m[0][2] * m.m[1][1]) * inv_det;

    r.m[1][0] = c01 * inv_det;
    r.m[1][1] = (m.m[0][0] * m.m[2][2] - m.m[0][2] * m.m[2][0]) * inv_det;
    r.m[1][2] = (m.m[0][2] * m.m[1][0] - m.m[0][0] * m.m[1][2]) * inv_det;

    r.m[2][0] = c02 * inv_det;
    r.m[2][1] = (m.m[0][1] * m.m[2][0] - m.m[0][0] * m.m[2][1]) * inv_det;
    r.m[2][2] = (m.m[0][0] * m.m[1][1] - m.m[0][1] * m.m[1][0]) * inv_det;

    *out = r;
    return true;
}

BQVM_API bool bqvm_mat3_approx_eq(bqvm_mat3_t a, bqvm_mat3_t b, double eps) {
    for (size_t i = 0; i < 3u; ++i) {
        for (size_t j = 0; j < 3u; ++j) {
            if (fabs(a.m[i][j] - b.m[i][j]) > eps) return false;
        }
    }
    return true;
}

BQVM_API bqvm_mat3_t bqvm_mat3_rotation_x(double rad) {
    double c = cos(rad);
    double s = sin(rad);
    bqvm_mat3_t r = bqvm_mat3_identity();
    r.m[1][1] =  c; r.m[1][2] = -s;
    r.m[2][1] =  s; r.m[2][2] =  c;
    return r;
}

BQVM_API bqvm_mat3_t bqvm_mat3_rotation_y(double rad) {
    double c = cos(rad);
    double s = sin(rad);
    bqvm_mat3_t r = bqvm_mat3_identity();
    r.m[0][0] =  c; r.m[0][2] =  s;
    r.m[2][0] = -s; r.m[2][2] =  c;
    return r;
}

BQVM_API bqvm_mat3_t bqvm_mat3_rotation_z(double rad) {
    double c = cos(rad);
    double s = sin(rad);
    bqvm_mat3_t r = bqvm_mat3_identity();
    r.m[0][0] =  c; r.m[0][1] = -s;
    r.m[1][0] =  s; r.m[1][1] =  c;
    return r;
}

BQVM_API bqvm_mat3_t bqvm_mat3_rotation_axis_angle(bqvm_vec3_t axis, double rad) {
    bqvm_vec3_t u;
    double c, s, t;
    bqvm_mat3_t r;

    if (!bqvm_vec3_normalize_checked(axis, &u)) {
        return bqvm_mat3_identity();
    }
    c = cos(rad);
    s = sin(rad);
    t = 1.0 - c;

    r.m[0][0] = t * u.x * u.x + c;
    r.m[0][1] = t * u.x * u.y - s * u.z;
    r.m[0][2] = t * u.x * u.z + s * u.y;

    r.m[1][0] = t * u.x * u.y + s * u.z;
    r.m[1][1] = t * u.y * u.y + c;
    r.m[1][2] = t * u.y * u.z - s * u.x;

    r.m[2][0] = t * u.x * u.z - s * u.y;
    r.m[2][1] = t * u.y * u.z + s * u.x;
    r.m[2][2] = t * u.z * u.z + c;
    return r;
}

/* =========================================================================
 * 4x4 Matrix Operations
 * ========================================================================= */
BQVM_API bqvm_mat4_t bqvm_mat4_zero(void) {
    bqvm_mat4_t r;
    memset(&r, 0, sizeof(r));
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_identity(void) {
    bqvm_mat4_t r = bqvm_mat4_zero();
    r.m[0][0] = 1.0;
    r.m[1][1] = 1.0;
    r.m[2][2] = 1.0;
    r.m[3][3] = 1.0;
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_from_rows(bqvm_vec4_t r0, bqvm_vec4_t r1, bqvm_vec4_t r2, bqvm_vec4_t r3) {
    bqvm_mat4_t r;
    r.m[0][0] = r0.x; r.m[0][1] = r0.y; r.m[0][2] = r0.z; r.m[0][3] = r0.w;
    r.m[1][0] = r1.x; r.m[1][1] = r1.y; r.m[1][2] = r1.z; r.m[1][3] = r1.w;
    r.m[2][0] = r2.x; r.m[2][1] = r2.y; r.m[2][2] = r2.z; r.m[2][3] = r2.w;
    r.m[3][0] = r3.x; r.m[3][1] = r3.y; r.m[3][2] = r3.z; r.m[3][3] = r3.w;
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_from_cols(bqvm_vec4_t c0, bqvm_vec4_t c1, bqvm_vec4_t c2, bqvm_vec4_t c3) {
    bqvm_mat4_t r;
    r.m[0][0] = c0.x; r.m[0][1] = c1.x; r.m[0][2] = c2.x; r.m[0][3] = c3.x;
    r.m[1][0] = c0.y; r.m[1][1] = c1.y; r.m[1][2] = c2.y; r.m[1][3] = c3.y;
    r.m[2][0] = c0.z; r.m[2][1] = c1.z; r.m[2][2] = c2.z; r.m[2][3] = c3.z;
    r.m[3][0] = c0.w; r.m[3][1] = c1.w; r.m[3][2] = c2.w; r.m[3][3] = c3.w;
    return r;
}

BQVM_API bqvm_vec4_t bqvm_mat4_row(bqvm_mat4_t m, size_t r) {
    if (r >= 4u) return bqvm_vec4_zero();
    return bqvm_vec4(m.m[r][0], m.m[r][1], m.m[r][2], m.m[r][3]);
}

BQVM_API bqvm_vec4_t bqvm_mat4_col(bqvm_mat4_t m, size_t c) {
    if (c >= 4u) return bqvm_vec4_zero();
    return bqvm_vec4(m.m[0][c], m.m[1][c], m.m[2][c], m.m[3][c]);
}

BQVM_API bqvm_mat4_t bqvm_mat4_add(bqvm_mat4_t a, bqvm_mat4_t b) {
    bqvm_mat4_t r;
    for (size_t i = 0; i < 4u; ++i) {
        for (size_t j = 0; j < 4u; ++j) {
            r.m[i][j] = a.m[i][j] + b.m[i][j];
        }
    }
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_sub(bqvm_mat4_t a, bqvm_mat4_t b) {
    bqvm_mat4_t r;
    for (size_t i = 0; i < 4u; ++i) {
        for (size_t j = 0; j < 4u; ++j) {
            r.m[i][j] = a.m[i][j] - b.m[i][j];
        }
    }
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_scale(bqvm_mat4_t m, double s) {
    bqvm_mat4_t r;
    for (size_t i = 0; i < 4u; ++i) {
        for (size_t j = 0; j < 4u; ++j) {
            r.m[i][j] = m.m[i][j] * s;
        }
    }
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_mul(bqvm_mat4_t a, bqvm_mat4_t b) {
    bqvm_mat4_t r;
    for (size_t i = 0; i < 4u; ++i) {
        for (size_t j = 0; j < 4u; ++j) {
            r.m[i][j] = a.m[i][0] * b.m[0][j] +
                        a.m[i][1] * b.m[1][j] +
                        a.m[i][2] * b.m[2][j] +
                        a.m[i][3] * b.m[3][j];
        }
    }
    return r;
}

BQVM_API bqvm_vec4_t bqvm_mat4_mul_vec(bqvm_mat4_t m, bqvm_vec4_t v) {
    return bqvm_vec4(
        m.m[0][0] * v.x + m.m[0][1] * v.y + m.m[0][2] * v.z + m.m[0][3] * v.w,
        m.m[1][0] * v.x + m.m[1][1] * v.y + m.m[1][2] * v.z + m.m[1][3] * v.w,
        m.m[2][0] * v.x + m.m[2][1] * v.y + m.m[2][2] * v.z + m.m[2][3] * v.w,
        m.m[3][0] * v.x + m.m[3][1] * v.y + m.m[3][2] * v.z + m.m[3][3] * v.w);
}

BQVM_API bqvm_mat4_t bqvm_mat4_transpose(bqvm_mat4_t m) {
    bqvm_mat4_t r;
    for (size_t i = 0; i < 4u; ++i) {
        for (size_t j = 0; j < 4u; ++j) {
            r.m[i][j] = m.m[j][i];
        }
    }
    return r;
}

BQVM_API double bqvm_mat4_trace(bqvm_mat4_t m) {
    return m.m[0][0] + m.m[1][1] + m.m[2][2] + m.m[3][3];
}

BQVM_API double bqvm_mat4_det(bqvm_mat4_t m) {
    double s0 = m.m[0][0] * m.m[1][1] - m.m[1][0] * m.m[0][1];
    double s1 = m.m[0][0] * m.m[1][2] - m.m[1][0] * m.m[0][2];
    double s2 = m.m[0][0] * m.m[1][3] - m.m[1][0] * m.m[0][3];
    double s3 = m.m[0][1] * m.m[1][2] - m.m[1][1] * m.m[0][2];
    double s4 = m.m[0][1] * m.m[1][3] - m.m[1][1] * m.m[0][3];
    double s5 = m.m[0][2] * m.m[1][3] - m.m[1][2] * m.m[0][3];

    double c5 = m.m[2][2] * m.m[3][3] - m.m[3][2] * m.m[2][3];
    double c4 = m.m[2][1] * m.m[3][3] - m.m[3][1] * m.m[2][3];
    double c3 = m.m[2][1] * m.m[3][2] - m.m[3][1] * m.m[2][2];
    double c2 = m.m[2][0] * m.m[3][3] - m.m[3][0] * m.m[2][3];
    double c1 = m.m[2][0] * m.m[3][2] - m.m[3][0] * m.m[2][2];
    double c0 = m.m[2][0] * m.m[3][1] - m.m[3][0] * m.m[2][1];

    return s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
}

BQVM_API bool bqvm_mat4_inverse(bqvm_mat4_t m, bqvm_mat4_t *out) {
    double s0 = m.m[0][0] * m.m[1][1] - m.m[1][0] * m.m[0][1];
    double s1 = m.m[0][0] * m.m[1][2] - m.m[1][0] * m.m[0][2];
    double s2 = m.m[0][0] * m.m[1][3] - m.m[1][0] * m.m[0][3];
    double s3 = m.m[0][1] * m.m[1][2] - m.m[1][1] * m.m[0][2];
    double s4 = m.m[0][1] * m.m[1][3] - m.m[1][1] * m.m[0][3];
    double s5 = m.m[0][2] * m.m[1][3] - m.m[1][2] * m.m[0][3];

    double c5 = m.m[2][2] * m.m[3][3] - m.m[3][2] * m.m[2][3];
    double c4 = m.m[2][1] * m.m[3][3] - m.m[3][1] * m.m[2][3];
    double c3 = m.m[2][1] * m.m[3][2] - m.m[3][1] * m.m[2][2];
    double c2 = m.m[2][0] * m.m[3][3] - m.m[3][0] * m.m[2][3];
    double c1 = m.m[2][0] * m.m[3][2] - m.m[3][0] * m.m[2][2];
    double c0 = m.m[2][0] * m.m[3][1] - m.m[3][0] * m.m[2][1];

    double det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    double inv_det;
    bqvm_mat4_t r;

    if (!out || fabs(det) <= BQVM_SINGULAR_EPSILON) {
        return false;
    }

    inv_det = 1.0 / det;

    r.m[0][0] = ( m.m[1][1] * c5 - m.m[1][2] * c4 + m.m[1][3] * c3) * inv_det;
    r.m[0][1] = (-m.m[0][1] * c5 + m.m[0][2] * c4 - m.m[0][3] * c3) * inv_det;
    r.m[0][2] = ( m.m[3][1] * s5 - m.m[3][2] * s4 + m.m[3][3] * s3) * inv_det;
    r.m[0][3] = (-m.m[2][1] * s5 + m.m[2][2] * s4 - m.m[2][3] * s3) * inv_det;

    r.m[1][0] = (-m.m[1][0] * c5 + m.m[1][2] * c2 - m.m[1][3] * c1) * inv_det;
    r.m[1][1] = ( m.m[0][0] * c5 - m.m[0][2] * c2 + m.m[0][3] * c1) * inv_det;
    r.m[1][2] = (-m.m[3][0] * s5 + m.m[3][2] * s2 - m.m[3][3] * s1) * inv_det;
    r.m[1][3] = ( m.m[2][0] * s5 - m.m[2][2] * s2 + m.m[2][3] * s1) * inv_det;

    r.m[2][0] = ( m.m[1][0] * c4 - m.m[1][1] * c2 + m.m[1][3] * c0) * inv_det;
    r.m[2][1] = (-m.m[0][0] * c4 + m.m[0][1] * c2 - m.m[0][3] * c0) * inv_det;
    r.m[2][2] = ( m.m[3][0] * s4 - m.m[3][1] * s2 + m.m[3][3] * s0) * inv_det;
    r.m[2][3] = (-m.m[2][0] * s4 + m.m[2][1] * s2 - m.m[2][3] * s0) * inv_det;

    r.m[3][0] = (-m.m[1][0] * c3 + m.m[1][1] * c1 - m.m[1][2] * c0) * inv_det;
    r.m[3][1] = ( m.m[0][0] * c3 - m.m[0][1] * c1 + m.m[0][2] * c0) * inv_det;
    r.m[3][2] = (-m.m[3][0] * s3 + m.m[3][1] * s1 - m.m[3][2] * s0) * inv_det;
    r.m[3][3] = ( m.m[2][0] * s3 - m.m[2][1] * s1 + m.m[2][2] * s0) * inv_det;

    *out = r;
    return true;
}

BQVM_API bool bqvm_mat4_approx_eq(bqvm_mat4_t a, bqvm_mat4_t b, double eps) {
    for (size_t i = 0; i < 4u; ++i) {
        for (size_t j = 0; j < 4u; ++j) {
            if (fabs(a.m[i][j] - b.m[i][j]) > eps) return false;
        }
    }
    return true;
}

/* =========================================================================
 * 3D Affine, Homogeneous, Camera, & Projection Transforms
 * ========================================================================= */
BQVM_API bqvm_mat4_t bqvm_mat4_translation(bqvm_vec3_t t) {
    bqvm_mat4_t r = bqvm_mat4_identity();
    r.m[0][3] = t.x;
    r.m[1][3] = t.y;
    r.m[2][3] = t.z;
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_scaling(bqvm_vec3_t s) {
    bqvm_mat4_t r = bqvm_mat4_zero();
    r.m[0][0] = s.x;
    r.m[1][1] = s.y;
    r.m[2][2] = s.z;
    r.m[3][3] = 1.0;
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_rotation_x(double rad) {
    double c = cos(rad);
    double s = sin(rad);
    bqvm_mat4_t r = bqvm_mat4_identity();
    r.m[1][1] =  c; r.m[1][2] = -s;
    r.m[2][1] =  s; r.m[2][2] =  c;
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_rotation_y(double rad) {
    double c = cos(rad);
    double s = sin(rad);
    bqvm_mat4_t r = bqvm_mat4_identity();
    r.m[0][0] =  c; r.m[0][2] =  s;
    r.m[2][0] = -s; r.m[2][2] =  c;
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_rotation_z(double rad) {
    double c = cos(rad);
    double s = sin(rad);
    bqvm_mat4_t r = bqvm_mat4_identity();
    r.m[0][0] =  c; r.m[0][1] = -s;
    r.m[1][0] =  s; r.m[1][1] =  c;
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_rotation_axis_angle(bqvm_vec3_t axis, double rad) {
    bqvm_mat3_t r3 = bqvm_mat3_rotation_axis_angle(axis, rad);
    bqvm_mat4_t r  = bqvm_mat4_identity();
    for (size_t i = 0; i < 3u; ++i) {
        for (size_t j = 0; j < 3u; ++j) {
            r.m[i][j] = r3.m[i][j];
        }
    }
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_trs(bqvm_vec3_t translation, bqvm_quat_t rotation, bqvm_vec3_t scale) {
    bqvm_mat3_t r3 = bqvm_quat_to_mat3(rotation);
    bqvm_mat4_t m  = bqvm_mat4_identity();

    m.m[0][0] = r3.m[0][0] * scale.x;
    m.m[1][0] = r3.m[1][0] * scale.x;
    m.m[2][0] = r3.m[2][0] * scale.x;

    m.m[0][1] = r3.m[0][1] * scale.y;
    m.m[1][1] = r3.m[1][1] * scale.y;
    m.m[2][1] = r3.m[2][1] * scale.y;

    m.m[0][2] = r3.m[0][2] * scale.z;
    m.m[1][2] = r3.m[1][2] * scale.z;
    m.m[2][2] = r3.m[2][2] * scale.z;

    m.m[0][3] = translation.x;
    m.m[1][3] = translation.y;
    m.m[2][3] = translation.z;
    return m;
}

BQVM_API bqvm_vec3_t bqvm_mat4_transform_point(bqvm_mat4_t m, bqvm_vec3_t p) {
    bqvm_vec4_t v4 = bqvm_mat4_mul_vec(m, bqvm_vec4(p.x, p.y, p.z, 1.0));
    if (v4.w != 1.0 && fabs(v4.w) > BQVM_SINGULAR_EPSILON) {
        double inv_w = 1.0 / v4.w;
        return bqvm_vec3(v4.x * inv_w, v4.y * inv_w, v4.z * inv_w);
    }
    return bqvm_vec3(v4.x, v4.y, v4.z);
}

BQVM_API bqvm_vec3_t bqvm_mat4_transform_dir(bqvm_mat4_t m, bqvm_vec3_t d) {
    return bqvm_vec3(
        m.m[0][0] * d.x + m.m[0][1] * d.y + m.m[0][2] * d.z,
        m.m[1][0] * d.x + m.m[1][1] * d.y + m.m[1][2] * d.z,
        m.m[2][0] * d.x + m.m[2][1] * d.y + m.m[2][2] * d.z);
}

BQVM_API bqvm_mat4_t bqvm_mat4_look_at(bqvm_vec3_t eye, bqvm_vec3_t center, bqvm_vec3_t up) {
    bqvm_vec3_t f, s, u;
    bqvm_mat4_t r;

    if (!bqvm_vec3_normalize_checked(bqvm_vec3_sub(center, eye), &f)) {
        return bqvm_mat4_identity();
    }
    if (!bqvm_vec3_normalize_checked(bqvm_vec3_cross(f, up), &s)) {
        return bqvm_mat4_identity();
    }
    u = bqvm_vec3_cross(s, f);

    r = bqvm_mat4_identity();
    r.m[0][0] =  s.x; r.m[0][1] =  s.y; r.m[0][2] =  s.z; r.m[0][3] = -bqvm_vec3_dot(s, eye);
    r.m[1][0] =  u.x; r.m[1][1] =  u.y; r.m[1][2] =  u.z; r.m[1][3] = -bqvm_vec3_dot(u, eye);
    r.m[2][0] = -f.x; r.m[2][1] = -f.y; r.m[2][2] = -f.z; r.m[2][3] =  bqvm_vec3_dot(f, eye);
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_perspective(double fovy_rad, double aspect, double z_near, double z_far) {
    double tan_half = tan(0.5 * fovy_rad);
    double dz = z_near - z_far;
    bqvm_mat4_t r = bqvm_mat4_zero();

    if (fabs(tan_half) <= BQVM_SINGULAR_EPSILON ||
        fabs(aspect) <= BQVM_SINGULAR_EPSILON ||
        fabs(dz) <= BQVM_SINGULAR_EPSILON) {
        return bqvm_mat4_identity();
    }

    r.m[0][0] = 1.0 / (aspect * tan_half);
    r.m[1][1] = 1.0 / tan_half;
    r.m[2][2] = (z_far + z_near) / dz;
    r.m[2][3] = (2.0 * z_far * z_near) / dz;
    r.m[3][2] = -1.0;
    return r;
}

BQVM_API bqvm_mat4_t bqvm_mat4_ortho(double left, double right, double bottom, double top, double z_near, double z_far) {
    double rl = right - left;
    double tb = top - bottom;
    double fn = z_far - z_near;
    bqvm_mat4_t r = bqvm_mat4_identity();

    if (fabs(rl) <= BQVM_SINGULAR_EPSILON ||
        fabs(tb) <= BQVM_SINGULAR_EPSILON ||
        fabs(fn) <= BQVM_SINGULAR_EPSILON) {
        return r;
    }

    r.m[0][0] =  2.0 / rl;
    r.m[1][1] =  2.0 / tb;
    r.m[2][2] = -2.0 / fn;
    r.m[0][3] = -(right + left) / rl;
    r.m[1][3] = -(top + bottom) / tb;
    r.m[2][3] = -(z_far + z_near) / fn;
    return r;
}
/* --- End bqvm_mat.c --- */

/* --- Begin bqvm_quat.c --- */
/*
 * bqvm_quat.c - Quaternions, axis-angle, ZYX Euler, Shepperd's method,
 *               shortest-arc two-vector rotation, NLERP, and SLERP
 */


BQVM_API bqvm_quat_t bqvm_quat(double w, double x, double y, double z) {
    bqvm_quat_t q;
    q.w = w;
    q.x = x;
    q.y = y;
    q.z = z;
    return q;
}

BQVM_API bqvm_quat_t bqvm_quat_identity(void) {
    return bqvm_quat(1.0, 0.0, 0.0, 0.0);
}

BQVM_API bqvm_quat_t bqvm_quat_conjugate(bqvm_quat_t q) {
    return bqvm_quat(q.w, -q.x, -q.y, -q.z);
}

BQVM_API double bqvm_quat_dot(bqvm_quat_t a, bqvm_quat_t b) {
    return a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
}

BQVM_API double bqvm_quat_norm_sq(bqvm_quat_t q) {
    return q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z;
}

BQVM_API double bqvm_quat_norm(bqvm_quat_t q) {
    return sqrt(bqvm_quat_norm_sq(q));
}

BQVM_API bool bqvm_quat_normalize_checked(bqvm_quat_t q, bqvm_quat_t *out) {
    double n = bqvm_quat_norm(q);
    double inv_n;
    if (!out) return false;
    if (n <= BQVM_SINGULAR_EPSILON) {
        *out = bqvm_quat_identity();
        return false;
    }
    inv_n = 1.0 / n;
    *out = bqvm_quat(q.w * inv_n, q.x * inv_n, q.y * inv_n, q.z * inv_n);
    return true;
}

BQVM_API bqvm_quat_t bqvm_quat_normalize(bqvm_quat_t q) {
    bqvm_quat_t out;
    (void)bqvm_quat_normalize_checked(q, &out);
    return out;
}

BQVM_API bool bqvm_quat_inverse(bqvm_quat_t q, bqvm_quat_t *out) {
    double nsq = bqvm_quat_norm_sq(q);
    double inv_nsq;
    if (!out || nsq <= BQVM_SINGULAR_EPSILON * BQVM_SINGULAR_EPSILON) {
        return false;
    }
    inv_nsq = 1.0 / nsq;
    *out = bqvm_quat(q.w * inv_nsq, -q.x * inv_nsq, -q.y * inv_nsq, -q.z * inv_nsq);
    return true;
}

BQVM_API bqvm_quat_t bqvm_quat_mul(bqvm_quat_t a, bqvm_quat_t b) {
    return bqvm_quat(
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w);
}

BQVM_API bqvm_vec3_t bqvm_quat_rotate_vec3(bqvm_quat_t q, bqvm_vec3_t v) {
    bqvm_quat_t qn;
    bqvm_vec3_t u, t;
    if (!bqvm_quat_normalize_checked(q, &qn)) {
        return v;
    }
    u = bqvm_vec3(qn.x, qn.y, qn.z);
    t = bqvm_vec3_scale(bqvm_vec3_cross(u, v), 2.0);
    return bqvm_vec3_add(v, bqvm_vec3_add(bqvm_vec3_scale(t, qn.w), bqvm_vec3_cross(u, t)));
}

/* -------------------------------------------------------------------------
 * Axis-Angle & ZYX Euler Conversions
 * ------------------------------------------------------------------------- */
BQVM_API bqvm_quat_t bqvm_quat_from_axis_angle(bqvm_vec3_t axis, double rad) {
    bqvm_vec3_t u;
    double half, s;
    if (!bqvm_vec3_normalize_checked(axis, &u)) {
        return bqvm_quat_identity();
    }
    half = 0.5 * rad;
    s    = sin(half);
    return bqvm_quat(cos(half), u.x * s, u.y * s, u.z * s);
}

BQVM_API void bqvm_quat_to_axis_angle(bqvm_quat_t q, bqvm_vec3_t *out_axis, double *out_rad) {
    bqvm_quat_t qn;
    double sin_half, rad;
    bqvm_vec3_t axis;

    if (!bqvm_quat_normalize_checked(q, &qn)) {
        if (out_axis) *out_axis = bqvm_vec3(1.0, 0.0, 0.0);
        if (out_rad)  *out_rad  = 0.0;
        return;
    }
    if (qn.w < 0.0) {
        qn = bqvm_quat(-qn.w, -qn.x, -qn.y, -qn.z);
    }
    sin_half = sqrt(qn.x * qn.x + qn.y * qn.y + qn.z * qn.z);
    rad      = 2.0 * atan2(sin_half, qn.w);
    if (sin_half <= BQVM_SINGULAR_EPSILON) {
        axis = bqvm_vec3(1.0, 0.0, 0.0);
        rad  = 0.0;
    } else {
        double inv_s = 1.0 / sin_half;
        axis = bqvm_vec3(qn.x * inv_s, qn.y * inv_s, qn.z * inv_s);
    }
    if (out_axis) *out_axis = axis;
    if (out_rad)  *out_rad  = rad;
}

BQVM_API bqvm_quat_t bqvm_quat_from_euler_zyx(double yaw_z, double pitch_y, double roll_x) {
    double cz = cos(0.5 * yaw_z);
    double sz = sin(0.5 * yaw_z);
    double cy = cos(0.5 * pitch_y);
    double sy = sin(0.5 * pitch_y);
    double cx = cos(0.5 * roll_x);
    double sx = sin(0.5 * roll_x);

    return bqvm_quat(
        cx * cy * cz + sx * sy * sz,
        sx * cy * cz - cx * sy * sz,
        cx * sy * cz + sx * cy * sz,
        cx * cy * sz - sx * sy * cz);
}

BQVM_API void bqvm_quat_to_euler_zyx(bqvm_quat_t q, double *out_yaw_z, double *out_pitch_y, double *out_roll_x) {
    bqvm_quat_t qn = bqvm_quat_normalize(q);
    double w = qn.w, x = qn.x, y = qn.y, z = qn.z;
    double sinp = 2.0 * (w * y - x * z);
    double yaw, pitch, roll;

    if (fabs(sinp) >= 1.0 - BQVM_EPSILON) {
        /* Gimbal lock at pitch = +-pi/2: fold coupled yaw/roll into yaw with roll = 0 */
        pitch = copysign(0.5 * BQVM_PI, sinp);
        roll  = 0.0;
        yaw   = atan2(-2.0 * (x * y - w * z), 1.0 - 2.0 * (x * x + z * z));
    } else {
        pitch = asin(bqvm_clamp_double(sinp, -1.0, 1.0));
        roll  = atan2(2.0 * (w * x + y * z), 1.0 - 2.0 * (x * x + y * y));
        yaw   = atan2(2.0 * (w * z + x * y), 1.0 - 2.0 * (y * y + z * z));
    }

    if (out_yaw_z)   *out_yaw_z   = yaw;
    if (out_pitch_y) *out_pitch_y = pitch;
    if (out_roll_x)  *out_roll_x  = roll;
}

/* -------------------------------------------------------------------------
 * Shortest-Arc Two-Vector Rotation
 * ------------------------------------------------------------------------- */
BQVM_API bqvm_quat_t bqvm_quat_from_two_vectors(bqvm_vec3_t from, bqvm_vec3_t to) {
    bqvm_vec3_t u, v;
    double d;

    if (!bqvm_vec3_normalize_checked(from, &u) ||
        !bqvm_vec3_normalize_checked(to, &v)) {
        return bqvm_quat_identity();
    }

    d = bqvm_vec3_dot(u, v);
    if (d >= 1.0 - BQVM_EPSILON) {
        return bqvm_quat_identity();
    }
    if (d <= -1.0 + BQVM_EPSILON) {
        /* 180-degree antipodal vectors: choose any unit axis orthogonal to `u` */
        bqvm_vec3_t ortho_seed = (fabs(u.x) < 0.9) ? bqvm_vec3(1.0, 0.0, 0.0)
                                                   : bqvm_vec3(0.0, 1.0, 0.0);
        bqvm_vec3_t axis = bqvm_vec3_normalize(bqvm_vec3_cross(ortho_seed, u));
        return bqvm_quat(0.0, axis.x, axis.y, axis.z);
    }

    {
        bqvm_vec3_t c = bqvm_vec3_cross(u, v);
        return bqvm_quat_normalize(bqvm_quat(1.0 + d, c.x, c.y, c.z));
    }
}

/* -------------------------------------------------------------------------
 * Quaternion <-> Matrix Conversions (Shepperd's 4-Branch Method)
 * ------------------------------------------------------------------------- */
BQVM_API bqvm_mat3_t bqvm_quat_to_mat3(bqvm_quat_t q) {
    bqvm_quat_t qn = bqvm_quat_normalize(q);
    double w = qn.w, x = qn.x, y = qn.y, z = qn.z;
    double xx = x * x, yy = y * y, zz = z * z;
    double xy = x * y, xz = x * z, yz = y * z;
    double wx = w * x, wy = w * y, wz = w * z;
    bqvm_mat3_t r;

    r.m[0][0] = 1.0 - 2.0 * (yy + zz);
    r.m[0][1] = 2.0 * (xy - wz);
    r.m[0][2] = 2.0 * (xz + wy);

    r.m[1][0] = 2.0 * (xy + wz);
    r.m[1][1] = 1.0 - 2.0 * (xx + zz);
    r.m[1][2] = 2.0 * (yz - wx);

    r.m[2][0] = 2.0 * (xz - wy);
    r.m[2][1] = 2.0 * (yz + wx);
    r.m[2][2] = 1.0 - 2.0 * (xx + yy);
    return r;
}

BQVM_API bqvm_mat4_t bqvm_quat_to_mat4(bqvm_quat_t q) {
    bqvm_mat3_t r3 = bqvm_quat_to_mat3(q);
    bqvm_mat4_t r  = bqvm_mat4_identity();
    for (size_t i = 0; i < 3u; ++i) {
        for (size_t j = 0; j < 3u; ++j) {
            r.m[i][j] = r3.m[i][j];
        }
    }
    return r;
}

BQVM_API bqvm_quat_t bqvm_quat_from_mat3(bqvm_mat3_t m) {
    double trace = m.m[0][0] + m.m[1][1] + m.m[2][2];
    bqvm_quat_t q;

    if (trace > 0.0) {
        double arg = 1.0 + trace;
        double s   = 2.0 * sqrt(arg > 0.0 ? arg : 0.0);
        q.w = 0.25 * s;
        q.x = (m.m[2][1] - m.m[1][2]) / s;
        q.y = (m.m[0][2] - m.m[2][0]) / s;
        q.z = (m.m[1][0] - m.m[0][1]) / s;
    } else if (m.m[0][0] > m.m[1][1] && m.m[0][0] > m.m[2][2]) {
        double arg = 1.0 + m.m[0][0] - m.m[1][1] - m.m[2][2];
        double s   = 2.0 * sqrt(arg > 0.0 ? arg : 0.0);
        q.w = (m.m[2][1] - m.m[1][2]) / s;
        q.x = 0.25 * s;
        q.y = (m.m[0][1] + m.m[1][0]) / s;
        q.z = (m.m[0][2] + m.m[2][0]) / s;
    } else if (m.m[1][1] > m.m[2][2]) {
        double arg = 1.0 + m.m[1][1] - m.m[0][0] - m.m[2][2];
        double s   = 2.0 * sqrt(arg > 0.0 ? arg : 0.0);
        q.w = (m.m[0][2] - m.m[2][0]) / s;
        q.x = (m.m[0][1] + m.m[1][0]) / s;
        q.y = 0.25 * s;
        q.z = (m.m[1][2] + m.m[2][1]) / s;
    } else {
        double arg = 1.0 + m.m[2][2] - m.m[0][0] - m.m[1][1];
        double s   = 2.0 * sqrt(arg > 0.0 ? arg : 0.0);
        q.w = (m.m[1][0] - m.m[0][1]) / s;
        q.x = (m.m[0][2] + m.m[2][0]) / s;
        q.y = (m.m[1][2] + m.m[2][1]) / s;
        q.z = 0.25 * s;
    }

    return bqvm_quat_normalize(q);
}

/* -------------------------------------------------------------------------
 * Interpolation & Comparison
 * ------------------------------------------------------------------------- */
BQVM_API bqvm_quat_t bqvm_quat_nlerp(bqvm_quat_t a, bqvm_quat_t b, double t) {
    bqvm_quat_t qa = bqvm_quat_normalize(a);
    bqvm_quat_t qb = bqvm_quat_normalize(b);
    if (bqvm_quat_dot(qa, qb) < 0.0) {
        qb = bqvm_quat(-qb.w, -qb.x, -qb.y, -qb.z);
    }
    return bqvm_quat_normalize(bqvm_quat(
        bqvm_lerp_double(qa.w, qb.w, t),
        bqvm_lerp_double(qa.x, qb.x, t),
        bqvm_lerp_double(qa.y, qb.y, t),
        bqvm_lerp_double(qa.z, qb.z, t)));
}

BQVM_API bqvm_quat_t bqvm_quat_slerp(bqvm_quat_t a, bqvm_quat_t b, double t) {
    bqvm_quat_t qa = bqvm_quat_normalize(a);
    bqvm_quat_t qb = bqvm_quat_normalize(b);
    double d = bqvm_quat_dot(qa, qb);
    double theta_0, theta, sin_theta, sin_theta_0, s0, s1;

    if (d < 0.0) {
        qb = bqvm_quat(-qb.w, -qb.x, -qb.y, -qb.z);
        d  = -d;
    }

    if (d > 0.9995) {
        return bqvm_quat_normalize(bqvm_quat(
            bqvm_lerp_double(qa.w, qb.w, t),
            bqvm_lerp_double(qa.x, qb.x, t),
            bqvm_lerp_double(qa.y, qb.y, t),
            bqvm_lerp_double(qa.z, qb.z, t)));
    }

    d           = bqvm_clamp_double(d, 0.0, 1.0);
    theta_0     = acos(d);
    theta       = theta_0 * t;
    sin_theta   = sin(theta);
    sin_theta_0 = sin(theta_0);
    s0          = cos(theta) - d * sin_theta / sin_theta_0;
    s1          = sin_theta / sin_theta_0;

    return bqvm_quat_normalize(bqvm_quat(
        s0 * qa.w + s1 * qb.w,
        s0 * qa.x + s1 * qb.x,
        s0 * qa.y + s1 * qb.y,
        s0 * qa.z + s1 * qb.z));
}

BQVM_API bool bqvm_quat_approx_eq(bqvm_quat_t a, bqvm_quat_t b, double eps) {
    return fabs(a.w - b.w) <= eps && fabs(a.x - b.x) <= eps &&
           fabs(a.y - b.y) <= eps && fabs(a.z - b.z) <= eps;
}

BQVM_API bool bqvm_quat_same_rotation(bqvm_quat_t a, bqvm_quat_t b, double eps) {
    bqvm_quat_t qa  = bqvm_quat_normalize(a);
    bqvm_quat_t qb  = bqvm_quat_normalize(b);
    bqvm_quat_t nqb = bqvm_quat(-qb.w, -qb.x, -qb.y, -qb.z);
    return bqvm_quat_approx_eq(qa, qb, eps) || bqvm_quat_approx_eq(qa, nqb, eps);
}
/* --- End bqvm_quat.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BQVM_IMPLEMENTATION_INCLUDED */
#endif /* BQVM_IMPLEMENTATION */
