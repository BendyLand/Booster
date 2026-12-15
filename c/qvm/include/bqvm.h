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
