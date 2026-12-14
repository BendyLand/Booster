# Boost.Date_Time in Pure C11 (`bdt`)

A self-contained, 100% thread-safe ISO C11 port of **Boost.Date_Time** (`boost::gregorian` + `boost::posix_time`) with zero `localtime` / `gmtime` / `TZ` global mutable state.

## Features

- **Proleptic Gregorian Civil Calendar (`bdt_date_t`)**: Exact `days_from_civil` / `civil_from_days` bijection across millions of years (including negative BCE years), leap-year and days-in-month queries, day-of-week, day-of-year, ISO-8601 week dates (`YYYY-Www-D`), `nth_weekday_of_month` (including last weekday `-1`), and clamped/sticky-EOM month & year arithmetic.
- **Nanosecond Durations (`bdt_duration_t`)**: Floor-normalized `(int64_t sec, int32_t nsec)` arithmetic covering ±292 billion years without sign-mismatch bugs around negative fractional seconds.
- **UTC Instants & Explicit-Offset Civil Timestamps (`bdt_instant_t`, `bdt_datetime_t`)**: C11 `timespec_get(..., TIME_UTC)` clock and pure-arithmetic timezone offset conversions (`±HH:MM`) without touching global `TZ` state.
- **Strict ISO-8601 / RFC 3339 Codec**: Date (`YYYY-MM-DD`, `YYYYMMDD`), timestamp (`YYYY-MM-DDTHH:MM:SS[.fff...][Z|±HH:MM]`), and duration (`PnDTnHnMn.nS`) parsing and formatting.

## Building & Testing

```bash
make          # Builds build/libbdt.so and generates single_header/bdt.h
make test     # Runs test suite against both shared library and single-header
```
