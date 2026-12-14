# Boost.Random in Pure C11 (`brand`)

A self-contained ISO C11 port of **Boost.Random** (`boost::random`) featuring explicit-state PRNG engines (zero global `rand()` state), unbiased integer & floating-point distributions, Marsaglia Polar Gaussian sampling, Fisher-Yates shuffle, and Li's Algorithm L reservoir sampling.

## Features

- **Explicit-State PRNG Engines**:
  - `brand_xoshiro256ss_t` (`xoshiro256**` 1.0) with $2^{128}$ `jump` and $2^{192}$ `long_jump` substream partitioning.
  - `brand_pcg32_t` (Melissa O'Neill's `PCG-XSH-RR 64/32`) with 63-bit stream selector and $O(\log \Delta)$ jump-ahead / rewind (`brand_pcg32_advance`).
  - `brand_splitmix64_t` 64-bit seeder & stream, plus polymorphic `brand_rng_t` view and `/dev/urandom` OS entropy seeders.
- **Distributions**: Unbiased rejection `brand_uniform_u64_bound` / `brand_uniform_u64` / `brand_uniform_i64`, 53-bit `brand_uniform_f64_01` / `brand_uniform_f64`, per-instance stateful `brand_normal_t` Gaussian distribution, `brand_bernoulli`, `brand_exponential`, and `brand_discrete_sample`.
- **Sampling & Shuffling**: Generic `brand_shuffle` (Fisher-Yates) and streaming + batch **Algorithm L Reservoir Sampling** (`brand_reservoir_t`, $O(k(1 + \log(N/k)))$ PRNG complexity).

## Building & Testing

```bash
make          # Builds build/libbrand.so and generates single_header/brand.h
make test     # Runs test suite against both shared library and single-header
```
