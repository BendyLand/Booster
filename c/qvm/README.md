# `bqvm` — Pure C11 Port of Boost.QVM (Quaternions, Vectors, Matrices)

A zero-dependency ISO C11 double-precision linear algebra and 3D spatial transformation library modeled after **Boost.QVM**, providing clean pass-by-value vector, row-major matrix, and quaternion types with exact analytical algorithms and numerical corner-case safeguards.

## Architecture & Feature Overview

1. **Scalar Utilities & Constants (`BQVM_PI`, `BQVM_EPSILON`)**
   - Degree/radian conversions (`bqvm_deg_to_rad`, `bqvm_rad_to_deg`) and tolerance comparison (`bqvm_approx_eq`).
2. **2D, 3D, & 4D Value Vectors (`bqvm_vec2_t`, `bqvm_vec3_t`, `bqvm_vec4_t`)**
   - Standard named fields (`x, y`, `x, y, z`, `x, y, z, w`) compatible with strict ISO C11 and C++ `extern "C"` without non-standard extensions.
   - Arithmetic (`add`, `sub`, `neg`, `scale`, `hadamard`), inner & outer products (`dot`, 2D scalar `cross`, 2D CCW `perp`, 3D `cross`), Euclidean metrics (`len_sq`, `len`, `dist`), zero-safe and status-checked normalization (`normalize`, `normalize_checked`), `lerp`, `reflect`, `project`, and homogeneous conversions (`bqvm_vec4_from_vec3`, `bqvm_vec3_xyz`, `bqvm_vec3_from_vec4`).
3. **Row-Major 2x2, 3x3, & 4x4 Matrices (`bqvm_mat2_t`, `bqvm_mat3_t`, `bqvm_mat4_t`)**
   - Row-major storage `m[row][col]` with column-vector multiplication convention (`v' = M * v`).
   - Constructors (`identity`, `zero`, `from_rows`, `from_cols`, `row`, `col`), algebra (`add`, `sub`, `scale`, `mul`, `mul_vec`, `transpose`, `trace`, `det`), and exact analytical 2x2, 3x3, and 4x4 cofactor/adjugate `inverse` with singularity detection (`|det| <= 1e-15`).
   - 3D right-handed affine & homogeneous transforms: `translation`, `scaling`, `rotation_x/y/z`, Rodrigues `rotation_axis_angle` (`mat3` & `mat4`), `trs` (`T * R * S`), `transform_point` (with homogeneous `w` divide), and `transform_dir`.
   - Right-handed camera & OpenGL `[-1, 1]` NDC clip-space projections: `bqvm_mat4_look_at`, `bqvm_mat4_perspective`, and `bqvm_mat4_ortho`.
4. **Quaternions (`bqvm_quat_t { w, x, y, z }`)**
   - Hamilton product (`bqvm_quat_mul`), `conjugate`, `dot`, `norm_sq`, `norm`, `normalize`, `normalize_checked`, `inverse`, and optimized vector rotation (`bqvm_quat_rotate_vec3`).
   - Conversions to/from axis-angle, intrinsic Z-Y'-X'' Euler angles (`bqvm_quat_from_euler_zyx`, `bqvm_quat_to_euler_zyx` with clean `+-pi/2` gimbal-lock handling), shortest-arc two-vector rotation (`bqvm_quat_from_two_vectors` handling parallel and 180-degree antipodal vectors), and 3x3/4x4 rotation matrices including **Shepperd's 4-branch method** (`bqvm_quat_from_mat3`) avoiding catastrophic cancellation.
   - Shortest-arc `bqvm_quat_nlerp`, `bqvm_quat_slerp` (with antipodal sign-flip and `dot > 0.9995` linear fallback), `bqvm_quat_approx_eq`, and `bqvm_quat_same_rotation` (`q == +-r`).

## Dual Distribution

1. **Single-Header-Only**: `single_header/bqvm.h` (`#define BQVM_HEADER_ONLY` or `#define BQVM_IMPLEMENTATION`, link with `-lm`)
2. **Single Linkable Shared Library**: `build/libbqvm.so` + `include/bqvm.h`

## Building & Testing

```bash
make          # Builds build/libbqvm.so and generates single_header/bqvm.h
make test     # Runs test suite against both libbqvm.so and single_header/bqvm.h
make clean    # Removes build/
```
