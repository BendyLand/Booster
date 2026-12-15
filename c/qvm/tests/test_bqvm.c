#ifdef USE_SINGLE_HEADER
#  define BQVM_HEADER_ONLY
#  include "bqvm.h"
#else
#  include "bqvm.h"
#endif

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int g_checks = 0;
static int g_fails  = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #cond); \
        g_fails++; \
    } \
} while (0)

/* -------------------------------------------------------------------------
 * 1. Constants & Scalar Helpers
 * ------------------------------------------------------------------------- */
static void test_scalars(void) {
    CHECK(bqvm_approx_eq(BQVM_PI, 3.14159265358979323846, 1e-15));
    CHECK(bqvm_approx_eq(BQVM_EPSILON, 1e-12, 1e-20));
    CHECK(bqvm_approx_eq(bqvm_deg_to_rad(0.0), 0.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_deg_to_rad(90.0), 0.5 * BQVM_PI, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_deg_to_rad(180.0), BQVM_PI, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_deg_to_rad(-45.0), -0.25 * BQVM_PI, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_rad_to_deg(BQVM_PI), 180.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_rad_to_deg(bqvm_deg_to_rad(137.5)), 137.5, BQVM_EPSILON));
    CHECK(!bqvm_approx_eq(1.0, 1.0 + 1e-6, BQVM_EPSILON));
}

/* -------------------------------------------------------------------------
 * 2. 2D, 3D, & 4D Vector Algebra & Geometry
 * ------------------------------------------------------------------------- */
static void test_vectors(void) {
    /* vec2 */
    bqvm_vec2_t z2 = bqvm_vec2_zero();
    CHECK(z2.x == 0.0 && z2.y == 0.0);

    bqvm_vec2_t a2 = bqvm_vec2(3.0, 4.0);
    bqvm_vec2_t b2 = bqvm_vec2(-1.0, 2.0);
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_add(a2, b2), bqvm_vec2(2.0, 6.0), BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_sub(a2, b2), bqvm_vec2(4.0, 2.0), BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_neg(a2), bqvm_vec2(-3.0, -4.0), BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_scale(a2, 2.5), bqvm_vec2(7.5, 10.0), BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_hadamard(a2, b2), bqvm_vec2(-3.0, 8.0), BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec2_dot(a2, b2), 5.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec2_cross(a2, b2), 10.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec2_cross(b2, a2), -10.0, BQVM_EPSILON));

    bqvm_vec2_t p2 = bqvm_vec2_perp(a2);
    CHECK(bqvm_vec2_approx_eq(p2, bqvm_vec2(-4.0, 3.0), BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec2_dot(a2, p2), 0.0, BQVM_EPSILON));

    CHECK(bqvm_approx_eq(bqvm_vec2_len_sq(a2), 25.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec2_len(a2), 5.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec2_dist(bqvm_vec2(1.0, 1.0), bqvm_vec2(4.0, 5.0)), 5.0, BQVM_EPSILON));

    bqvm_vec2_t n2 = bqvm_vec2_normalize(a2);
    CHECK(bqvm_vec2_approx_eq(n2, bqvm_vec2(0.6, 0.8), BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_normalize(z2), z2, BQVM_EPSILON));

    bqvm_vec2_t chk2;
    CHECK(bqvm_vec2_normalize_checked(a2, &chk2));
    CHECK(bqvm_vec2_approx_eq(chk2, n2, BQVM_EPSILON));
    CHECK(!bqvm_vec2_normalize_checked(z2, &chk2));
    CHECK(bqvm_vec2_approx_eq(chk2, z2, BQVM_EPSILON));
    CHECK(!bqvm_vec2_normalize_checked(a2, NULL));

    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_lerp(a2, b2, 0.0), a2, BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_lerp(a2, b2, 1.0), b2, BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_lerp(a2, b2, 0.25), bqvm_vec2(2.0, 3.5), BQVM_EPSILON));

    CHECK(bqvm_vec2_approx_eq(
        bqvm_vec2_reflect(bqvm_vec2(1.0, -1.0), bqvm_vec2(0.0, 1.0)),
        bqvm_vec2(1.0, 1.0), BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_reflect(a2, z2), a2, BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(
        bqvm_vec2_project(bqvm_vec2(3.0, 4.0), bqvm_vec2(2.0, 0.0)),
        bqvm_vec2(3.0, 0.0), BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_vec2_project(a2, z2), z2, BQVM_EPSILON));

    /* vec3 */
    bqvm_vec3_t z3 = bqvm_vec3_zero();
    bqvm_vec3_t a3 = bqvm_vec3(1.0, 2.0, 2.0);
    bqvm_vec3_t b3 = bqvm_vec3(4.0, -5.0, 6.0);
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_add(a3, b3), bqvm_vec3(5.0, -3.0, 8.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_sub(a3, b3), bqvm_vec3(-3.0, 7.0, -4.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_neg(a3), bqvm_vec3(-1.0, -2.0, -2.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_scale(a3, -3.0), bqvm_vec3(-3.0, -6.0, -6.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_hadamard(a3, b3), bqvm_vec3(4.0, -10.0, 12.0), BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec3_dot(a3, b3), 6.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec3_len_sq(a3), 9.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec3_len(a3), 3.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec3_dist(z3, a3), 3.0, BQVM_EPSILON));

    /* Cross product identities: X x Y = Z, orthogonality, anti-commutativity, Lagrange */
    bqvm_vec3_t ex = bqvm_vec3(1.0, 0.0, 0.0);
    bqvm_vec3_t ey = bqvm_vec3(0.0, 1.0, 0.0);
    bqvm_vec3_t ez = bqvm_vec3(0.0, 0.0, 1.0);
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_cross(ex, ey), ez, BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_cross(ey, ez), ex, BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_cross(ez, ex), ey, BQVM_EPSILON));

    bqvm_vec3_t c3 = bqvm_vec3_cross(a3, b3);
    CHECK(bqvm_approx_eq(bqvm_vec3_dot(c3, a3), 0.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec3_dot(c3, b3), 0.0, BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_cross(b3, a3), bqvm_vec3_neg(c3), BQVM_EPSILON));
    CHECK(bqvm_approx_eq(
        bqvm_vec3_len_sq(c3) + bqvm_vec3_dot(a3, b3) * bqvm_vec3_dot(a3, b3),
        bqvm_vec3_len_sq(a3) * bqvm_vec3_len_sq(b3),
        BQVM_EPSILON));

    bqvm_vec3_t chk3;
    CHECK(bqvm_vec3_normalize_checked(a3, &chk3));
    CHECK(bqvm_approx_eq(bqvm_vec3_len(chk3), 1.0, BQVM_EPSILON));
    CHECK(!bqvm_vec3_normalize_checked(z3, &chk3));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_normalize(z3), z3, BQVM_EPSILON));

    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_lerp(a3, b3, 0.5), bqvm_vec3(2.5, -1.5, 4.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(
        bqvm_vec3_reflect(bqvm_vec3(2.0, -3.0, 1.0), bqvm_vec3(0.0, 1.0, 0.0)),
        bqvm_vec3(2.0, 3.0, 1.0), BQVM_EPSILON));
    bqvm_vec3_t proj3 = bqvm_vec3_project(b3, a3);
    bqvm_vec3_t rej3  = bqvm_vec3_sub(b3, proj3);
    CHECK(bqvm_approx_eq(bqvm_vec3_dot(rej3, a3), 0.0, BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_project(b3, z3), z3, BQVM_EPSILON));

    /* vec4 & homogeneous conversions */
    bqvm_vec4_t z4 = bqvm_vec4_zero();
    bqvm_vec4_t a4 = bqvm_vec4(1.0, -2.0, 2.0, 4.0);
    bqvm_vec4_t b4 = bqvm_vec4(-3.0, 1.0, 0.5, 2.0);
    CHECK(bqvm_vec4_approx_eq(bqvm_vec4_from_vec3(a3, 1.0), bqvm_vec4(1.0, 2.0, 2.0, 1.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_xyz(bqvm_vec4(6.0, 8.0, 10.0, 2.0)), bqvm_vec3(6.0, 8.0, 10.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_from_vec4(bqvm_vec4(6.0, 8.0, 10.0, 2.0)), bqvm_vec3(3.0, 4.0, 5.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_vec3_from_vec4(bqvm_vec4(6.0, 8.0, 10.0, 0.0)), bqvm_vec3(6.0, 8.0, 10.0), BQVM_EPSILON));

    CHECK(bqvm_vec4_approx_eq(bqvm_vec4_add(a4, b4), bqvm_vec4(-2.0, -1.0, 2.5, 6.0), BQVM_EPSILON));
    CHECK(bqvm_vec4_approx_eq(bqvm_vec4_sub(a4, b4), bqvm_vec4(4.0, -3.0, 1.5, 2.0), BQVM_EPSILON));
    CHECK(bqvm_vec4_approx_eq(bqvm_vec4_neg(a4), bqvm_vec4(-1.0, 2.0, -2.0, -4.0), BQVM_EPSILON));
    CHECK(bqvm_vec4_approx_eq(bqvm_vec4_scale(a4, 0.5), bqvm_vec4(0.5, -1.0, 1.0, 2.0), BQVM_EPSILON));
    CHECK(bqvm_vec4_approx_eq(bqvm_vec4_hadamard(a4, b4), bqvm_vec4(-3.0, -2.0, 1.0, 8.0), BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec4_dot(a4, b4), 4.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec4_len_sq(a4), 25.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec4_len(a4), 5.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec4_dist(z4, a4), 5.0, BQVM_EPSILON));

    bqvm_vec4_t chk4;
    CHECK(bqvm_vec4_normalize_checked(a4, &chk4));
    CHECK(bqvm_approx_eq(bqvm_vec4_len(chk4), 1.0, BQVM_EPSILON));
    CHECK(!bqvm_vec4_normalize_checked(z4, &chk4));
    CHECK(bqvm_vec4_approx_eq(bqvm_vec4_normalize(z4), z4, BQVM_EPSILON));
    CHECK(bqvm_vec4_approx_eq(bqvm_vec4_lerp(a4, b4, 0.5), bqvm_vec4(-1.0, -0.5, 1.25, 3.0), BQVM_EPSILON));
    CHECK(bqvm_vec4_approx_eq(
        bqvm_vec4_reflect(bqvm_vec4(1.0, 2.0, 3.0, -4.0), bqvm_vec4(0.0, 0.0, 0.0, 1.0)),
        bqvm_vec4(1.0, 2.0, 3.0, 4.0), BQVM_EPSILON));
    bqvm_vec4_t proj4 = bqvm_vec4_project(a4, b4);
    CHECK(bqvm_approx_eq(bqvm_vec4_dot(bqvm_vec4_sub(a4, proj4), b4), 0.0, BQVM_EPSILON));
}

/* -------------------------------------------------------------------------
 * 3. 2x2, 3x3, & 4x4 Matrices + Analytical Inverses
 * ------------------------------------------------------------------------- */
static void test_matrices_core(void) {
    /* mat2 */
    bqvm_mat2_t i2 = bqvm_mat2_identity();
    bqvm_mat2_t z2 = bqvm_mat2_zero();
    bqvm_mat2_t m2 = bqvm_mat2_from_rows(bqvm_vec2(4.0, 7.0), bqvm_vec2(2.0, 6.0));
    bqvm_mat2_t c2 = bqvm_mat2_from_cols(bqvm_vec2(4.0, 2.0), bqvm_vec2(7.0, 6.0));
    CHECK(bqvm_mat2_approx_eq(m2, c2, BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_mat2_row(m2, 1u), bqvm_vec2(2.0, 6.0), BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_mat2_col(m2, 1u), bqvm_vec2(7.0, 6.0), BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_mat2_trace(m2), 10.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_mat2_det(m2), 10.0, BQVM_EPSILON));
    CHECK(bqvm_mat2_approx_eq(bqvm_mat2_sub(bqvm_mat2_add(m2, i2), i2), m2, BQVM_EPSILON));
    CHECK(bqvm_mat2_approx_eq(bqvm_mat2_scale(z2, 5.0), z2, BQVM_EPSILON));
    CHECK(bqvm_mat2_approx_eq(bqvm_mat2_transpose(bqvm_mat2_transpose(m2)), m2, BQVM_EPSILON));
    CHECK(bqvm_vec2_approx_eq(bqvm_mat2_mul_vec(m2, bqvm_vec2(1.0, -1.0)), bqvm_vec2(-3.0, -4.0), BQVM_EPSILON));

    bqvm_mat2_t inv2;
    CHECK(bqvm_mat2_inverse(m2, &inv2));
    CHECK(bqvm_mat2_approx_eq(bqvm_mat2_mul(m2, inv2), i2, BQVM_EPSILON));
    CHECK(bqvm_mat2_approx_eq(bqvm_mat2_mul(inv2, m2), i2, BQVM_EPSILON));
    CHECK(!bqvm_mat2_inverse(bqvm_mat2_from_rows(bqvm_vec2(1.0, 2.0), bqvm_vec2(2.0, 4.0)), &inv2));
    CHECK(!bqvm_mat2_inverse(m2, NULL));

    /* mat3 */
    bqvm_mat3_t i3 = bqvm_mat3_identity();
    bqvm_mat3_t a3 = bqvm_mat3_from_rows(
        bqvm_vec3( 2.0, -1.0,  0.0),
        bqvm_vec3(-1.0,  2.0, -1.0),
        bqvm_vec3( 0.0, -1.0,  2.0));
    bqvm_mat3_t b3 = bqvm_mat3_from_cols(
        bqvm_vec3(1.0, 2.0, 3.0),
        bqvm_vec3(0.0, 4.0, 5.0),
        bqvm_vec3(1.0, 0.0, 6.0));
    CHECK(bqvm_approx_eq(bqvm_mat3_trace(a3), 6.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_mat3_det(a3), 4.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_mat3_det(b3), 22.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(
        bqvm_mat3_det(bqvm_mat3_mul(a3, b3)),
        bqvm_mat3_det(a3) * bqvm_mat3_det(b3),
        1e-10));
    CHECK(bqvm_mat3_approx_eq(
        bqvm_mat3_transpose(bqvm_mat3_mul(a3, b3)),
        bqvm_mat3_mul(bqvm_mat3_transpose(b3), bqvm_mat3_transpose(a3)),
        BQVM_EPSILON));

    bqvm_mat3_t inv3;
    CHECK(bqvm_mat3_inverse(b3, &inv3));
    CHECK(bqvm_mat3_approx_eq(bqvm_mat3_mul(b3, inv3), i3, BQVM_EPSILON));
    CHECK(bqvm_mat3_approx_eq(bqvm_mat3_mul(inv3, b3), i3, BQVM_EPSILON));

    bqvm_mat3_t sing3 = bqvm_mat3_from_rows(
        bqvm_vec3(1.0, 2.0, 3.0),
        bqvm_vec3(4.0, 5.0, 6.0),
        bqvm_vec3(5.0, 7.0, 9.0));
    CHECK(!bqvm_mat3_inverse(sing3, &inv3));

    /* mat4 */
    bqvm_mat4_t i4 = bqvm_mat4_identity();
    bqvm_mat4_t a4 = bqvm_mat4_from_rows(
        bqvm_vec4( 4.0, -1.0,  2.0,  3.0),
        bqvm_vec4( 0.0, -2.0,  7.0, -4.0),
        bqvm_vec4( 0.0,  0.0,  6.0,  5.0),
        bqvm_vec4( 0.0,  0.0,  0.0,  3.0));
    CHECK(bqvm_approx_eq(bqvm_mat4_trace(a4), 11.0, BQVM_EPSILON));
    /* Upper-triangular determinant = product of diagonal = 4 * (-2) * 6 * 3 = -144 */
    CHECK(bqvm_approx_eq(bqvm_mat4_det(a4), -144.0, BQVM_EPSILON));

    /* Dense non-symmetric 4x4 matrix inverse check */
    bqvm_mat4_t d4 = bqvm_mat4_from_rows(
        bqvm_vec4( 3.0,  2.0, -1.0,  4.0),
        bqvm_vec4( 1.0, -3.0,  5.0,  2.0),
        bqvm_vec4(-2.0,  4.0,  1.0, -3.0),
        bqvm_vec4( 5.0,  1.0,  2.0,  6.0));
    bqvm_mat4_t d4_cols = bqvm_mat4_from_cols(
        bqvm_mat4_col(d4, 0u),
        bqvm_mat4_col(d4, 1u),
        bqvm_mat4_col(d4, 2u),
        bqvm_mat4_col(d4, 3u));
    CHECK(bqvm_mat4_approx_eq(d4, d4_cols, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(
        bqvm_mat4_det(bqvm_mat4_mul(a4, d4)),
        bqvm_mat4_det(a4) * bqvm_mat4_det(d4),
        1e-8));
    CHECK(bqvm_mat4_approx_eq(
        bqvm_mat4_transpose(bqvm_mat4_mul(a4, d4)),
        bqvm_mat4_mul(bqvm_mat4_transpose(d4), bqvm_mat4_transpose(a4)),
        1e-10));

    bqvm_mat4_t inv4;
    CHECK(bqvm_mat4_inverse(d4, &inv4));
    CHECK(bqvm_mat4_approx_eq(bqvm_mat4_mul(d4, inv4), i4, BQVM_EPSILON));
    CHECK(bqvm_mat4_approx_eq(bqvm_mat4_mul(inv4, d4), i4, BQVM_EPSILON));

    bqvm_vec4_t rhs = bqvm_vec4(7.0, -11.0, 13.0, -5.0);
    bqvm_vec4_t sol = bqvm_mat4_mul_vec(inv4, rhs);
    CHECK(bqvm_vec4_approx_eq(bqvm_mat4_mul_vec(d4, sol), rhs, 1e-10));

    bqvm_mat4_t sing4 = d4;
    sing4.m[3][0] = d4.m[0][0] + d4.m[1][0];
    sing4.m[3][1] = d4.m[0][1] + d4.m[1][1];
    sing4.m[3][2] = d4.m[0][2] + d4.m[1][2];
    sing4.m[3][3] = d4.m[0][3] + d4.m[1][3];
    CHECK(!bqvm_mat4_inverse(sing4, &inv4));
}

/* -------------------------------------------------------------------------
 * 4. 3D Affine Transforms, TRS, Camera Look-At, & Projections
 * ------------------------------------------------------------------------- */
static void test_transforms_and_camera(void) {
    /* Right-handed X, Y, Z rotations */
    double half_pi = 0.5 * BQVM_PI;
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(bqvm_mat4_rotation_x(half_pi), bqvm_vec3(0.0, 1.0, 0.0)),
        bqvm_vec3(0.0, 0.0, 1.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(bqvm_mat4_rotation_y(half_pi), bqvm_vec3(0.0, 0.0, 1.0)),
        bqvm_vec3(1.0, 0.0, 0.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(bqvm_mat4_rotation_z(half_pi), bqvm_vec3(1.0, 0.0, 0.0)),
        bqvm_vec3(0.0, 1.0, 0.0), BQVM_EPSILON));

    /* Rodrigues axis-angle matches X/Y/Z and preserves length + determinant +1 */
    CHECK(bqvm_mat4_approx_eq(
        bqvm_mat4_rotation_axis_angle(bqvm_vec3(5.0, 0.0, 0.0), 1.23),
        bqvm_mat4_rotation_x(1.23), BQVM_EPSILON));
    CHECK(bqvm_mat4_approx_eq(
        bqvm_mat4_rotation_axis_angle(bqvm_vec3(0.0, 3.0, 0.0), -0.77),
        bqvm_mat4_rotation_y(-0.77), BQVM_EPSILON));
    CHECK(bqvm_mat4_approx_eq(
        bqvm_mat4_rotation_axis_angle(bqvm_vec3(0.0, 0.0, 2.0), 2.41),
        bqvm_mat4_rotation_z(2.41), BQVM_EPSILON));
    CHECK(bqvm_mat3_approx_eq(
        bqvm_mat3_rotation_axis_angle(bqvm_vec3_zero(), 1.0),
        bqvm_mat3_identity(), BQVM_EPSILON));

    bqvm_mat3_t rod3 = bqvm_mat3_rotation_axis_angle(bqvm_vec3(1.0, 2.0, -3.0), 0.95);
    CHECK(bqvm_approx_eq(bqvm_mat3_det(rod3), 1.0, BQVM_EPSILON));
    CHECK(bqvm_mat3_approx_eq(
        bqvm_mat3_mul(rod3, bqvm_mat3_transpose(rod3)),
        bqvm_mat3_identity(), BQVM_EPSILON));

    /* TRS == T * R * S and sequential scale -> rotate -> translate */
    bqvm_vec3_t tr  = bqvm_vec3(10.0, -20.0, 30.0);
    bqvm_vec3_t sc  = bqvm_vec3(2.0, 3.0, 4.0);
    bqvm_quat_t rot = bqvm_quat_from_axis_angle(bqvm_vec3(1.0, 1.0, 1.0), 2.0 * BQVM_PI / 3.0);
    bqvm_mat4_t trs = bqvm_mat4_trs(tr, rot, sc);
    bqvm_mat4_t manual_trs = bqvm_mat4_mul(
        bqvm_mat4_translation(tr),
        bqvm_mat4_mul(bqvm_quat_to_mat4(rot), bqvm_mat4_scaling(sc)));
    CHECK(bqvm_mat4_approx_eq(trs, manual_trs, BQVM_EPSILON));

    /* 120 deg around (1,1,1) cyclically permutes (X -> Y -> Z -> X) */
    bqvm_vec3_t pt = bqvm_vec3(1.0, 2.0, 3.0);
    /* Scale: (2, 6, 12) -> Rotate 120 deg around (1,1,1): (12, 2, 6) -> Translate: (22, -18, 36) */
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(trs, pt),
        bqvm_vec3(22.0, -18.0, 36.0), BQVM_EPSILON));
    /* transform_dir ignores translation */
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_dir(trs, pt),
        bqvm_vec3(12.0, 2.0, 6.0), BQVM_EPSILON));

    /* Camera look_at (right-handed: eye -> origin, center -> (0, 0, -dist)) */
    bqvm_vec3_t eye    = bqvm_vec3(3.0, 4.0, 10.0);
    bqvm_vec3_t center = bqvm_vec3(3.0, 4.0, 2.0);
    bqvm_vec3_t up     = bqvm_vec3(0.0, 1.0, 0.0);
    bqvm_mat4_t view   = bqvm_mat4_look_at(eye, center, up);
    CHECK(bqvm_vec3_approx_eq(bqvm_mat4_transform_point(view, eye), bqvm_vec3_zero(), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_mat4_transform_point(view, center), bqvm_vec3(0.0, 0.0, -8.0), BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_mat4_det(view), 1.0, BQVM_EPSILON));

    /* Oblique camera look_at */
    bqvm_vec3_t eye2    = bqvm_vec3(5.0, 7.0, -3.0);
    bqvm_vec3_t center2 = bqvm_vec3(-1.0, 2.0, 4.0);
    bqvm_mat4_t view2   = bqvm_mat4_look_at(eye2, center2, bqvm_vec3(0.0, 1.0, 0.0));
    double d_ec = bqvm_vec3_dist(eye2, center2);
    CHECK(bqvm_vec3_approx_eq(bqvm_mat4_transform_point(view2, eye2), bqvm_vec3_zero(), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(bqvm_mat4_transform_point(view2, center2), bqvm_vec3(0.0, 0.0, -d_ec), BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_mat4_det(view2), 1.0, BQVM_EPSILON));
    CHECK(bqvm_mat4_approx_eq(bqvm_mat4_look_at(eye2, eye2, up), bqvm_mat4_identity(), BQVM_EPSILON));

    /* Perspective projection (right-handed OpenGL NDC [-1, 1]) */
    double fovy   = bqvm_deg_to_rad(60.0);
    double aspect = 16.0 / 9.0;
    double z_near = 0.5;
    double z_far  = 100.0;
    bqvm_mat4_t persp = bqvm_mat4_perspective(fovy, aspect, z_near, z_far);
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(persp, bqvm_vec3(0.0, 0.0, -z_near)),
        bqvm_vec3(0.0, 0.0, -1.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(persp, bqvm_vec3(0.0, 0.0, -z_far)),
        bqvm_vec3(0.0, 0.0, 1.0), BQVM_EPSILON));

    double top_near   = z_near * tan(0.5 * fovy);
    double right_near = aspect * top_near;
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(persp, bqvm_vec3(right_near, top_near, -z_near)),
        bqvm_vec3(1.0, 1.0, -1.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(persp, bqvm_vec3(-right_near, -top_near, -z_near)),
        bqvm_vec3(-1.0, -1.0, -1.0), BQVM_EPSILON));

    /* Orthographic projection (right-handed OpenGL NDC [-1, 1]) */
    bqvm_mat4_t ortho = bqvm_mat4_ortho(-10.0, 30.0, -5.0, 15.0, 1.0, 51.0);
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(ortho, bqvm_vec3(-10.0, -5.0, -1.0)),
        bqvm_vec3(-1.0, -1.0, -1.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(ortho, bqvm_vec3(30.0, 15.0, -51.0)),
        bqvm_vec3(1.0, 1.0, 1.0), BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat4_transform_point(ortho, bqvm_vec3(10.0, 5.0, -26.0)),
        bqvm_vec3(0.0, 0.0, 0.0), BQVM_EPSILON));
}

/* -------------------------------------------------------------------------
 * 5. Quaternions: Hamilton Algebra, Shepperd's 4 Branches, Gimbal Lock, SLERP
 * ------------------------------------------------------------------------- */
static void test_quaternions(void) {
    /* Hamilton basis identities: i^2 = j^2 = k^2 = ijk = -1 */
    bqvm_quat_t qi = bqvm_quat(0.0, 1.0, 0.0, 0.0);
    bqvm_quat_t qj = bqvm_quat(0.0, 0.0, 1.0, 0.0);
    bqvm_quat_t qk = bqvm_quat(0.0, 0.0, 0.0, 1.0);
    bqvm_quat_t neg_one = bqvm_quat(-1.0, 0.0, 0.0, 0.0);

    CHECK(bqvm_quat_approx_eq(bqvm_quat_mul(qi, qi), neg_one, BQVM_EPSILON));
    CHECK(bqvm_quat_approx_eq(bqvm_quat_mul(qj, qj), neg_one, BQVM_EPSILON));
    CHECK(bqvm_quat_approx_eq(bqvm_quat_mul(qk, qk), neg_one, BQVM_EPSILON));
    CHECK(bqvm_quat_approx_eq(bqvm_quat_mul(bqvm_quat_mul(qi, qj), qk), neg_one, BQVM_EPSILON));
    CHECK(bqvm_quat_approx_eq(bqvm_quat_mul(qi, qj), qk, BQVM_EPSILON));
    CHECK(bqvm_quat_approx_eq(bqvm_quat_mul(qj, qk), qi, BQVM_EPSILON));
    CHECK(bqvm_quat_approx_eq(bqvm_quat_mul(qk, qi), qj, BQVM_EPSILON));

    /* Non-unit quaternion inverse & norm */
    bqvm_quat_t gq = bqvm_quat(2.0, -1.0, 2.0, 4.0);
    CHECK(bqvm_approx_eq(bqvm_quat_norm_sq(gq), 25.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_quat_norm(gq), 5.0, BQVM_EPSILON));
    CHECK(bqvm_quat_approx_eq(bqvm_quat_conjugate(gq), bqvm_quat(2.0, 1.0, -2.0, -4.0), BQVM_EPSILON));

    bqvm_quat_t gq_inv;
    CHECK(bqvm_quat_inverse(gq, &gq_inv));
    CHECK(bqvm_quat_approx_eq(bqvm_quat_mul(gq, gq_inv), bqvm_quat_identity(), BQVM_EPSILON));
    CHECK(bqvm_quat_approx_eq(bqvm_quat_mul(gq_inv, gq), bqvm_quat_identity(), BQVM_EPSILON));
    CHECK(!bqvm_quat_inverse(bqvm_quat(0.0, 0.0, 0.0, 0.0), &gq_inv));
    CHECK(!bqvm_quat_inverse(gq, NULL));

    /* Rotation homomorphism & equivalence with q * (0, v) * q^-1 and quat_to_mat3 */
    bqvm_quat_t q1 = bqvm_quat_from_axis_angle(bqvm_vec3(1.0, 2.0, 3.0), 0.85);
    bqvm_quat_t q2 = bqvm_quat_from_axis_angle(bqvm_vec3(-2.0, 1.0, 0.5), 1.35);
    bqvm_vec3_t v  = bqvm_vec3(3.5, -2.0, 4.25);

    bqvm_vec3_t r12_seq = bqvm_quat_rotate_vec3(q1, bqvm_quat_rotate_vec3(q2, v));
    bqvm_vec3_t r12_mul = bqvm_quat_rotate_vec3(bqvm_quat_mul(q1, q2), v);
    CHECK(bqvm_vec3_approx_eq(r12_seq, r12_mul, BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(
        bqvm_mat3_mul_vec(bqvm_quat_to_mat3(q1), v),
        bqvm_quat_rotate_vec3(q1, v), BQVM_EPSILON));

    /* Non-unit scaled quaternion rotates identically to unit quaternion */
    bqvm_quat_t q1_scaled = bqvm_quat(q1.w * 3.7, q1.x * 3.7, q1.y * 3.7, q1.z * 3.7);
    CHECK(bqvm_vec3_approx_eq(bqvm_quat_rotate_vec3(q1_scaled, v), bqvm_quat_rotate_vec3(q1, v), BQVM_EPSILON));
    CHECK(bqvm_quat_same_rotation(q1, bqvm_quat(-q1.w, -q1.x, -q1.y, -q1.z), BQVM_EPSILON));
    CHECK(!bqvm_quat_approx_eq(q1, bqvm_quat(-q1.w, -q1.x, -q1.y, -q1.z), BQVM_EPSILON));

    /* Axis-angle round-trip (including zero angle & negated quaternion) */
    bqvm_vec3_t out_ax;
    double out_rad = -1.0;
    bqvm_quat_to_axis_angle(bqvm_quat(-q1.w, -q1.x, -q1.y, -q1.z), &out_ax, &out_rad);
    CHECK(bqvm_approx_eq(out_rad, 0.85, BQVM_EPSILON));
    CHECK(bqvm_vec3_approx_eq(out_ax, bqvm_vec3_normalize(bqvm_vec3(1.0, 2.0, 3.0)), BQVM_EPSILON));

    bqvm_quat_to_axis_angle(bqvm_quat_identity(), &out_ax, &out_rad);
    CHECK(bqvm_approx_eq(out_rad, 0.0, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(bqvm_vec3_len(out_ax), 1.0, BQVM_EPSILON));

    /* ZYX Euler angles: match R_z(yaw) * R_y(pitch) * R_x(roll) & round-trip */
    double yaw_in   =  0.75;
    double pitch_in = -0.45;
    double roll_in  =  1.15;
    bqvm_quat_t qe = bqvm_quat_from_euler_zyx(yaw_in, pitch_in, roll_in);
    bqvm_mat3_t re_expected = bqvm_mat3_mul(
        bqvm_mat3_rotation_z(yaw_in),
        bqvm_mat3_mul(bqvm_mat3_rotation_y(pitch_in), bqvm_mat3_rotation_x(roll_in)));
    CHECK(bqvm_mat3_approx_eq(bqvm_quat_to_mat3(qe), re_expected, BQVM_EPSILON));

    double yaw_out = 0.0, pitch_out = 0.0, roll_out = 0.0;
    bqvm_quat_to_euler_zyx(qe, &yaw_out, &pitch_out, &roll_out);
    CHECK(bqvm_approx_eq(yaw_out, yaw_in, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(pitch_out, pitch_in, BQVM_EPSILON));
    CHECK(bqvm_approx_eq(roll_out, roll_in, BQVM_EPSILON));

    /* Gimbal lock at pitch = +pi/2 and pitch = -pi/2 (with non-zero coupled roll!) */
    double gimbal_pitches[2] = { 0.5 * BQVM_PI, -0.5 * BQVM_PI };
    for (int i = 0; i < 2; ++i) {
        bqvm_quat_t qg = bqvm_quat_from_euler_zyx(0.9, gimbal_pitches[i], 0.35);
        double gy = 0.0, gp = 0.0, gr = 0.0;
        bqvm_quat_to_euler_zyx(qg, &gy, &gp, &gr);
        CHECK(bqvm_approx_eq(gp, gimbal_pitches[i], 1e-10));
        CHECK(bqvm_approx_eq(gr, 0.0, BQVM_EPSILON));
        bqvm_quat_t qg_reconstructed = bqvm_quat_from_euler_zyx(gy, gp, gr);
        CHECK(bqvm_quat_same_rotation(qg, qg_reconstructed, 1e-10));
        CHECK(bqvm_mat3_approx_eq(bqvm_quat_to_mat3(qg), bqvm_quat_to_mat3(qg_reconstructed), 1e-10));
    }

    /* Shortest-arc two-vector construction: general, parallel, and 180-deg antipodal */
    bqvm_vec3_t pairs[6][2] = {
        { { 1.0,  2.0,  3.0 }, { -3.0,  1.0,  2.0 } }, /* general oblique */
        { { 2.0,  4.0,  6.0 }, {  1.0,  2.0,  3.0 } }, /* parallel */
        { { 1.0,  0.0,  0.0 }, { -1.0,  0.0,  0.0 } }, /* antipodal along X */
        { { 0.0,  1.0,  0.0 }, {  0.0, -1.0,  0.0 } }, /* antipodal along Y */
        { { 0.0,  0.0,  1.0 }, {  0.0,  0.0, -1.0 } }, /* antipodal along Z */
        { { 1.0, -2.0,  3.0 }, { -2.0,  4.0, -6.0 } }  /* antipodal diagonal */
    };
    for (int i = 0; i < 6; ++i) {
        bqvm_quat_t q2v = bqvm_quat_from_two_vectors(pairs[i][0], pairs[i][1]);
        CHECK(bqvm_approx_eq(bqvm_quat_norm(q2v), 1.0, BQVM_EPSILON));
        bqvm_vec3_t u_from = bqvm_vec3_normalize(pairs[i][0]);
        bqvm_vec3_t u_to   = bqvm_vec3_normalize(pairs[i][1]);
        CHECK(bqvm_vec3_approx_eq(bqvm_quat_rotate_vec3(q2v, u_from), u_to, 1e-10));
    }

    /* Shepperd's 4-branch matrix -> quaternion conversion:
     *   Branch 0: trace > 0 (small angle)
     *   Branch 1: trace <= 0, m[0][0] largest (near 180 deg around X-dominant axis)
     *   Branch 2: trace <= 0, m[1][1] largest (near 180 deg around Y-dominant axis)
     *   Branch 3: trace <= 0, m[2][2] largest (near 180 deg around Z-dominant axis)
     */
    bqvm_quat_t shepperd_cases[7] = {
        bqvm_quat_from_axis_angle(bqvm_vec3(1.0, 2.0, 3.0), 0.6),
        bqvm_quat_from_axis_angle(bqvm_vec3(1.0, 0.0, 0.0), BQVM_PI),
        bqvm_quat_from_axis_angle(bqvm_vec3(0.0, 1.0, 0.0), BQVM_PI),
        bqvm_quat_from_axis_angle(bqvm_vec3(0.0, 0.0, 1.0), BQVM_PI),
        bqvm_quat_from_axis_angle(bqvm_vec3(1.0, 0.15, -0.10), 3.12),
        bqvm_quat_from_axis_angle(bqvm_vec3(-0.12, 1.0, 0.18), 3.10),
        bqvm_quat_from_axis_angle(bqvm_vec3(0.09, -0.14, 1.0), 3.13)
    };
    for (int i = 0; i < 7; ++i) {
        bqvm_mat3_t rm = bqvm_quat_to_mat3(shepperd_cases[i]);
        bqvm_quat_t qr = bqvm_quat_from_mat3(rm);
        CHECK(bqvm_approx_eq(bqvm_quat_norm(qr), 1.0, BQVM_EPSILON));
        CHECK(bqvm_quat_same_rotation(shepperd_cases[i], qr, BQVM_EPSILON));
        CHECK(bqvm_mat3_approx_eq(bqvm_quat_to_mat3(qr), rm, BQVM_EPSILON));
    }

    /* SLERP & NLERP: constant angular speed, shortest-arc antipodal sign flip, & near-parallel fallback */
    bqvm_quat_t qa = bqvm_quat_identity();
    bqvm_quat_t qb = bqvm_quat_from_axis_angle(bqvm_vec3(0.0, 0.0, 1.0), 0.5 * BQVM_PI);

    CHECK(bqvm_quat_same_rotation(bqvm_quat_slerp(qa, qb, 0.0), qa, BQVM_EPSILON));
    CHECK(bqvm_quat_same_rotation(bqvm_quat_slerp(qa, qb, 1.0), qb, BQVM_EPSILON));
    CHECK(bqvm_quat_same_rotation(bqvm_quat_nlerp(qa, qb, 0.0), qa, BQVM_EPSILON));
    CHECK(bqvm_quat_same_rotation(bqvm_quat_nlerp(qa, qb, 1.0), qb, BQVM_EPSILON));
    /* At t = 0.5, NLERP and SLERP agree along the bisector */
    CHECK(bqvm_quat_same_rotation(
        bqvm_quat_nlerp(qa, qb, 0.5),
        bqvm_quat_slerp(qa, qb, 0.5), BQVM_EPSILON));

    /* Constant angular velocity check for SLERP across t = 0.25, 0.50, 0.75 */
    for (int k = 1; k <= 3; ++k) {
        double tk = 0.25 * (double)k;
        bqvm_quat_t qk_slerp = bqvm_quat_slerp(qa, qb, tk);
        bqvm_quat_t qk_exact = bqvm_quat_from_axis_angle(bqvm_vec3(0.0, 0.0, 1.0), tk * 0.5 * BQVM_PI);
        CHECK(bqvm_quat_same_rotation(qk_slerp, qk_exact, BQVM_EPSILON));
    }

    /* Antipodal hemisphere sign-flip: slerp(qa, -qb, 0.5) must take the 45-deg shortest arc, NOT 135-deg! */
    bqvm_quat_t neg_qb = bqvm_quat(-qb.w, -qb.x, -qb.y, -qb.z);
    CHECK(bqvm_quat_dot(qa, neg_qb) < 0.0);
    bqvm_quat_t mid_antipodal = bqvm_quat_slerp(qa, neg_qb, 0.5);
    bqvm_quat_t mid_expected  = bqvm_quat_from_axis_angle(bqvm_vec3(0.0, 0.0, 1.0), 0.25 * BQVM_PI);
    CHECK(bqvm_quat_same_rotation(mid_antipodal, mid_expected, BQVM_EPSILON));
    CHECK(bqvm_quat_same_rotation(bqvm_quat_nlerp(qa, neg_qb, 0.5), mid_expected, BQVM_EPSILON));

    /* Near-parallel SLERP fallback (dot > 0.9995, e.g. 1e-4 rad) */
    bqvm_quat_t q_tiny = bqvm_quat_from_axis_angle(bqvm_vec3(0.0, 1.0, 0.0), 1e-4);
    CHECK(bqvm_quat_dot(qa, q_tiny) > 0.9995);
    bqvm_quat_t q_tiny_mid = bqvm_quat_slerp(qa, q_tiny, 0.5);
    bqvm_quat_t q_tiny_exp = bqvm_quat_from_axis_angle(bqvm_vec3(0.0, 1.0, 0.0), 0.5e-4);
    CHECK(bqvm_quat_same_rotation(q_tiny_mid, q_tiny_exp, BQVM_EPSILON));
}

int main(void) {
    test_scalars();
    test_vectors();
    test_matrices_core();
    test_transforms_and_camera();
    test_quaternions();

    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d assertions failed.\n", g_fails, g_checks);
        return EXIT_FAILURE;
    }
    printf("All %d assertions passed.\n", g_checks);
    return EXIT_SUCCESS;
}
