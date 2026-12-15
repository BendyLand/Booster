/*
 * bqvm_quat.c - Quaternions, axis-angle, ZYX Euler, Shepperd's method,
 *               shortest-arc two-vector rotation, NLERP, and SLERP
 */

#include "bqvm_internal.h"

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
