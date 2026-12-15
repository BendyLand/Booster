# `btest` — Pure C11 (+ POSIX `execution_monitor`) Port of Boost.Test

A zero-dependency ISO C11 implementation of **Boost.Test** combining an explicit-context unit test runner, rich value-printing and floating-point assertions, structured unified/caret string & side-by-side hex binary diffs, POSIX signal/crash isolation (`sigaltstack` + `sigaction` + `sigsetjmp`), a property/fuzz runner with automatic counterexample shrinking, a monotonic nanosecond micro-benchmark harness, and Human-Readable / JUnit XML / JSON reporters.

## Architecture & Feature Overview

1. **Explicit-Context Unit Test Runner & Suite Hierarchy (`btest_runner_t`)**
   - Zero mandatory global singletons (`btest_runner_init` / `btest_runner_destroy`), plus an optional convenient default runner (`btest_default_runner()`).
   - Suites, plain test cases (`btest_add_case`), setup/teardown fixtures (`btest_add_case_with_fixture` with guaranteed teardown even on `BTEST_REQUIRE` abort or caught signal), parameterized data-driven cases (`btest_add_data_case`), and expected-signal cases (`btest_add_expected_signal_case`).
   - Wildcard & exclude test filter (`btest_filter_match`) supporting `*`, `?`, suite prefixes, comma-separated tokens, and `-exclude` rules, plus `btest_run_cli` (`--run_test=...`, `--list_content`, `--report_format=hrf|junit|json`, `--no_catch_signals`, `--seed=...`).
2. **Rich Assertions, Floating-Point Tolerance & Structured Diffs**
   - `BTEST_CHECK*` (non-fatal) and `BTEST_REQUIRE*` (aborts only the current test case via `siglongjmp` while continuing remaining cases).
   - Typed 64-bit signed/unsigned, pointer, string, and memory comparisons (`BTEST_CHECK_EQ_I64`, `BTEST_CHECK_EQ_U64`, `BTEST_CHECK_EQ_STR`, `BTEST_CHECK_EQ_MEM`, etc.).
   - IEEE-754 floating-point relative tolerance (`btest_float_close_rel`, `BTEST_CHECK_CLOSE_F64`), absolute smallness (`btest_float_small`, `BTEST_CHECK_SMALL_F64`), and exact binary64 ULP distance (`btest_float_ulp_dist`, `BTEST_CHECK_ULP_F64`).
   - Multi-line unified + column-caret string diffs (`btest_diff_strings`) and side-by-side hex/ASCII binary diffs (`btest_diff_bytes`).
3. **Signal / Crash Isolation (`boost::execution_monitor`)**
   - Installs a heap-allocated alternate signal stack (`sigaltstack`) and `sigaction(SA_ONSTACK | SA_NODEFER)` handlers for `SIGSEGV`, `SIGABRT`, `SIGFPE`, `SIGILL`, and `SIGBUS`, recovering via `siglongjmp`, recording the caught signal, restoring previous handlers, and continuing subsequent test cases.
4. **Property / Fuzz Runner with Counterexample Shrinking (`btest_prop_run`)**
   - Deterministic SplitMix64 generator (`btest_gen_i64_range`, `btest_gen_u64_range`, `btest_gen_f64_range`, `btest_gen_bool`, `btest_gen_bytes`, `btest_gen_ascii_str`) with automatic binary-search & chunk-deletion (`ddmin`) shrinking toward minimal counterexamples.
5. **Monotonic Nanosecond Micro-Benchmark Harness (`btest_bench_run`)**
   - Auto-calibrating `CLOCK_MONOTONIC` harness with `btest_do_not_optimize` barrier computing `min_ns`, `median_ns`, `mean_ns`, `p95_ns`, `stddev_ns`, `ops_per_sec`, and `bytes_per_sec`.
6. **Reporters (`btest_report_hrf`, `btest_report_junit_xml`, `btest_report_json`)**
   - Emit directly to `FILE *`, caller buffers, or size-query calls (`opt_out_len`).

## Dual Distribution

1. **Single-Header-Only**: `single_header/btest.h` (`#define BTEST_HEADER_ONLY` or `#define BTEST_IMPLEMENTATION`, link with `-lm`)
2. **Single Linkable Shared Library**: `build/libbtest.so` + `include/btest.h`

## Building & Testing

```bash
make          # Builds build/libbtest.so and generates single_header/btest.h
make test     # Runs test suite against both libbtest.so and single_header/btest.h
make clean    # Removes build/
```
