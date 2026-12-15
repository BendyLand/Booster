/*
 * bqvm_mat.c - Row-major 2x2, 3x3, and 4x4 matrices, analytical inverses,
 *              3D affine transforms, and right-handed camera/projection matrices
 */

#include "bqvm_internal.h"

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
