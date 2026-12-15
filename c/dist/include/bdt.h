/*
 * single_header/bdt.h - Single-Header Pure C11 Boost.Date_Time Port
 *
 * USAGE:
 *   Option A (Multi-file project, stb-style):
 *     In ONE .c file before including this header:
 *       #define BDT_IMPLEMENTATION
 *       #include "bdt.h"
 *     In all other files:
 *       #include "bdt.h"
 *
 *   Option B (Pure header-only / static linkage in a single TU):
 *       #define BDT_HEADER_ONLY
 *       #include "bdt.h"
 */
#ifdef BDT_HEADER_ONLY
#  ifndef BDT_STATIC
#    define BDT_STATIC
#  endif
#  ifndef BDT_IMPLEMENTATION
#    define BDT_IMPLEMENTATION
#  endif
#endif

#ifndef BDT_H
#define BDT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BDT_API
#  if defined(BDT_STATIC)
#    if defined(__GNUC__) || defined(__clang__)
#      define BDT_API static __attribute__((unused))
#    else
#      define BDT_API static
#    endif
#  elif defined(_WIN32) || defined(__CYGWIN__)
#    if defined(BDT_SHARED_BUILD)
#      define BDT_API __declspec(dllexport)
#    elif defined(BDT_SHARED)
#      define BDT_API __declspec(dllimport)
#    else
#      define BDT_API
#    endif
#  elif defined(BDT_SHARED_BUILD) && (defined(__GNUC__) || defined(__clang__))
#    define BDT_API __attribute__((visibility("default")))
#  else
#    define BDT_API
#  endif
#endif

/* Proleptic Gregorian civil calendar date */
typedef struct bdt_date_t {
    int32_t year;
    uint8_t month; /* 1..12 */
    uint8_t day;   /* 1..31 */
} bdt_date_t;

/* Day of week matching boost::date_time::weekdays (Sunday = 0 .. Saturday = 6) */
typedef enum bdt_weekday_t {
    BDT_SUNDAY    = 0,
    BDT_MONDAY    = 1,
    BDT_TUESDAY   = 2,
    BDT_WEDNESDAY = 3,
    BDT_THURSDAY  = 4,
    BDT_FRIDAY    = 5,
    BDT_SATURDAY  = 6
} bdt_weekday_t;

/* Signed nanosecond-resolution duration (normalized: 0 <= nsec < 1000000000, floor-sec) */
typedef struct bdt_duration_t {
    int64_t sec;
    int32_t nsec;
} bdt_duration_t;

/* UTC Unix epoch instant (1970-01-01T00:00:00Z == {0, 0}; normalized 0 <= nsec < 1000000000) */
typedef struct bdt_instant_t {
    int64_t epoch_sec;
    int32_t nsec;
} bdt_instant_t;

/* Broken-down civil date-time with explicit UTC offset (zero global TZ / localtime state) */
typedef struct bdt_datetime_t {
    bdt_date_t date;
    uint8_t    hour;          /* 0..23 */
    uint8_t    minute;        /* 0..59 */
    uint8_t    second;        /* 0..60 (60 allowed on parse for leap seconds) */
    uint32_t   nanosecond;    /* 0..999999999 */
    int16_t    tz_offset_min; /* Minutes east of UTC (e.g. +120 for +02:00, -300 for -05:00) */
    bool       has_tz;        /* false for naive local ISO-8601 timestamps without offset */
} bdt_datetime_t;

typedef enum bdt_frac_precision_t {
    BDT_FRAC_AUTO   = -1, /* Omit if 0; otherwise 3, 6, or 9 digits without trailing triplets */
    BDT_FRAC_NONE   = 0,
    BDT_FRAC_MILLIS = 3,
    BDT_FRAC_MICROS = 6,
    BDT_FRAC_NANOS  = 9
} bdt_frac_precision_t;

/* --- Civil Calendar Queries & Howard Hinnant Proleptic Gregorian Bijection --- */

BDT_API bdt_date_t    bdt_date_make(int32_t year, uint8_t month, uint8_t day);
BDT_API bool          bdt_is_leap_year(int32_t year);
BDT_API uint8_t       bdt_days_in_month(int32_t year, uint8_t month);
BDT_API uint16_t      bdt_days_in_year(int32_t year);
BDT_API bool          bdt_date_is_valid(bdt_date_t d);

/* Days relative to Unix epoch 1970-01-01 (1970-01-01 -> 0, 1969-12-31 -> -1) */
BDT_API int64_t       bdt_days_from_civil(bdt_date_t d);
BDT_API bdt_date_t    bdt_civil_from_days(int64_t epoch_days);

BDT_API bdt_weekday_t bdt_weekday_from_days(int64_t epoch_days);
BDT_API bdt_weekday_t bdt_date_weekday(bdt_date_t d);
BDT_API const char   *bdt_weekday_short_name(bdt_weekday_t wd);
BDT_API uint16_t      bdt_day_of_year(bdt_date_t d);
BDT_API bool          bdt_iso_week_date(bdt_date_t d,
                                        int32_t *out_iso_year,
                                        uint8_t *out_iso_week,
                                        uint8_t *out_iso_weekday);

/* Date generators & calendar arithmetic */
BDT_API bdt_date_t    bdt_end_of_month(int32_t year, uint8_t month);
/* nth = 1..5 for 1st..5th weekday in month, or nth = -1 for last weekday in month */
BDT_API bool          bdt_nth_weekday_of_month(int32_t year,
                                               uint8_t month,
                                               bdt_weekday_t wd,
                                               int nth,
                                               bdt_date_t *out);
BDT_API bdt_date_t    bdt_next_weekday(bdt_date_t d, bdt_weekday_t target_wd);
BDT_API bdt_date_t    bdt_prev_weekday(bdt_date_t d, bdt_weekday_t target_wd);

BDT_API bdt_date_t    bdt_date_add_days(bdt_date_t d, int64_t delta_days);
BDT_API int64_t       bdt_date_diff_days(bdt_date_t a, bdt_date_t b);
BDT_API bdt_date_t    bdt_date_add_months(bdt_date_t d, int32_t delta_months);
BDT_API bdt_date_t    bdt_date_add_months_eom(bdt_date_t d, int32_t delta_months, bool preserve_eom);
BDT_API bdt_date_t    bdt_date_add_years(bdt_date_t d, int32_t delta_years);
BDT_API int           bdt_date_cmp(bdt_date_t a, bdt_date_t b);
BDT_API bool          bdt_date_eq(bdt_date_t a, bdt_date_t b);

/* --- Duration Helpers --- */

BDT_API bdt_duration_t bdt_dur_normalize(int64_t sec, int64_t nsec);
BDT_API bdt_duration_t bdt_dur_days(int64_t d);
BDT_API bdt_duration_t bdt_dur_hours(int64_t h);
BDT_API bdt_duration_t bdt_dur_minutes(int64_t m);
BDT_API bdt_duration_t bdt_dur_seconds(int64_t s);
BDT_API bdt_duration_t bdt_dur_millis(int64_t ms);
BDT_API bdt_duration_t bdt_dur_micros(int64_t us);
BDT_API bdt_duration_t bdt_dur_nanos(int64_t ns);

BDT_API bdt_duration_t bdt_dur_add(bdt_duration_t a, bdt_duration_t b);
BDT_API bdt_duration_t bdt_dur_sub(bdt_duration_t a, bdt_duration_t b);
BDT_API bdt_duration_t bdt_dur_neg(bdt_duration_t d);
BDT_API bdt_duration_t bdt_dur_abs(bdt_duration_t d);
BDT_API int            bdt_dur_cmp(bdt_duration_t a, bdt_duration_t b);

/* Truncating toward zero (matching boost::posix_time::time_duration::total_*) */
BDT_API int64_t        bdt_dur_total_seconds(bdt_duration_t d);
BDT_API int64_t        bdt_dur_total_millis(bdt_duration_t d);
BDT_API int64_t        bdt_dur_total_micros(bdt_duration_t d);
BDT_API int64_t        bdt_dur_total_nanos(bdt_duration_t d);

/* --- Instant & Civil Date-Time Conversions (Zero Global TZ State) --- */

BDT_API bdt_instant_t  bdt_instant_make(int64_t epoch_sec, int64_t nsec);
BDT_API bdt_instant_t  bdt_instant_now_utc(void);
BDT_API bdt_instant_t  bdt_instant_add(bdt_instant_t t, bdt_duration_t d);
BDT_API bdt_duration_t bdt_instant_diff(bdt_instant_t a, bdt_instant_t b);
BDT_API int            bdt_instant_cmp(bdt_instant_t a, bdt_instant_t b);

BDT_API bool           bdt_datetime_is_valid(const bdt_datetime_t *dt);
BDT_API bool           bdt_datetime_to_instant(const bdt_datetime_t *dt, bdt_instant_t *out_utc);
BDT_API bdt_datetime_t bdt_instant_to_datetime(bdt_instant_t utc, int16_t tz_offset_min);
BDT_API bdt_datetime_t bdt_instant_to_utc(bdt_instant_t utc);

/* --- ISO-8601 / RFC 3339 Formatting & Parsing --- */

BDT_API int  bdt_format_date_iso(bdt_date_t d, char *buf, size_t buf_size);
BDT_API bool bdt_parse_date_iso(const char *str, bdt_date_t *out);
BDT_API bool bdt_parse_date_iso_n(const char *str, size_t len, bdt_date_t *out);

BDT_API int  bdt_format_datetime_iso(const bdt_datetime_t *dt,
                                     bdt_frac_precision_t prec,
                                     char *buf,
                                     size_t buf_size);
BDT_API bool bdt_parse_datetime_iso(const char *str, bdt_datetime_t *out);
BDT_API bool bdt_parse_datetime_iso_n(const char *str, size_t len, bdt_datetime_t *out);

BDT_API int  bdt_format_duration_iso(bdt_duration_t d, char *buf, size_t buf_size);
BDT_API bool bdt_parse_duration_iso(const char *str, bdt_duration_t *out);

#ifdef __cplusplus
}
#endif

#endif /* BDT_H */

#ifdef BDT_IMPLEMENTATION
#ifndef BDT_IMPLEMENTATION_INCLUDED
#define BDT_IMPLEMENTATION_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif

#define BDT_AMALGAMATED 1

/* --- Begin bdt_internal.h --- */
#ifndef BDT_INTERNAL_H
#define BDT_INTERNAL_H


#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define BDT_NS_PER_SEC  1000000000LL
#define BDT_NS_PER_MS   1000000LL
#define BDT_NS_PER_US   1000LL
#define BDT_SEC_PER_MIN 60LL
#define BDT_SEC_PER_HR  3600LL
#define BDT_SEC_PER_DAY 86400LL

static inline bool bdt_is_digit(char c) {
    return c >= '0' && c <= '9';
}

/* Floor division of signed integer `a` by positive divisor `b` (b > 0) */
static inline int64_t bdt_floor_div(int64_t a, int64_t b, int64_t *out_rem) {
    int64_t q = a / b;
    int64_t r = a % b;
    if (r < 0) {
        q -= 1;
        r += b;
    }
    if (out_rem) {
        *out_rem = r;
    }
    return q;
}

#endif /* BDT_INTERNAL_H */
/* --- End bdt_internal.h --- */

/* --- Begin bdt.c --- */
/* --- Civil Calendar Queries & Proleptic Gregorian Math --- */

BDT_API bdt_date_t bdt_date_make(int32_t year, uint8_t month, uint8_t day) {
    bdt_date_t d;
    d.year  = year;
    d.month = month;
    d.day   = day;
    return d;
}

BDT_API bool bdt_is_leap_year(int32_t year) {
    return (year % 4 == 0) && ((year % 100 != 0) || (year % 400 == 0));
}

BDT_API uint8_t bdt_days_in_month(int32_t year, uint8_t month) {
    static const uint8_t k_days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1u || month > 12u) {
        return 0u;
    }
    if (month == 2u && bdt_is_leap_year(year)) {
        return 29u;
    }
    return k_days[month - 1u];
}

BDT_API uint16_t bdt_days_in_year(int32_t year) {
    return bdt_is_leap_year(year) ? 366u : 365u;
}

BDT_API bool bdt_date_is_valid(bdt_date_t d) {
    if (d.month < 1u || d.month > 12u) {
        return false;
    }
    uint8_t dim = bdt_days_in_month(d.year, d.month);
    return d.day >= 1u && d.day <= dim;
}

/* Howard Hinnant's proleptic Gregorian civil -> epoch days (1970-01-01 == 0) */
BDT_API int64_t bdt_days_from_civil(bdt_date_t d) {
    int64_t y = (int64_t)d.year - ((d.month <= 2u) ? 1LL : 0LL);
    int64_t era = (y >= 0LL ? y : y - 399LL) / 400LL;
    uint32_t yoe = (uint32_t)(y - era * 400LL); /* [0, 399] */
    uint32_t m_adj = (d.month > 2u) ? ((uint32_t)d.month - 3u) : ((uint32_t)d.month + 9u);
    uint32_t doy = (153u * m_adj + 2u) / 5u + (uint32_t)d.day - 1u; /* [0, 365] */
    uint32_t doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;        /* [0, 146096] */
    return era * 146097LL + (int64_t)doe - 719468LL;
}

BDT_API bdt_date_t bdt_civil_from_days(int64_t epoch_days) {
    int64_t z = epoch_days + 719468LL;
    int64_t era = (z >= 0LL ? z : z - 146096LL) / 146097LL;
    uint32_t doe = (uint32_t)(z - era * 146097LL); /* [0, 146096] */
    uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u; /* [0, 399] */
    int64_t y = (int64_t)yoe + era * 400LL;
    uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u); /* [0, 365] */
    uint32_t mp = (5u * doy + 2u) / 153u;                      /* [0, 11] */
    uint32_t day = doy - (153u * mp + 2u) / 5u + 1u;           /* [1, 31] */
    uint32_t month = (mp < 10u) ? (mp + 3u) : (mp - 9u);       /* [1, 12] */
    y += (month <= 2u) ? 1LL : 0LL;

    bdt_date_t out;
    out.year  = (int32_t)y;
    out.month = (uint8_t)month;
    out.day   = (uint8_t)day;
    return out;
}

BDT_API bdt_weekday_t bdt_weekday_from_days(int64_t epoch_days) {
    int64_t rem = 0;
    (void)bdt_floor_div(epoch_days + 4LL, 7LL, &rem);
    return (bdt_weekday_t)rem;
}

BDT_API bdt_weekday_t bdt_date_weekday(bdt_date_t d) {
    return bdt_weekday_from_days(bdt_days_from_civil(d));
}

BDT_API const char *bdt_weekday_short_name(bdt_weekday_t wd) {
    static const char *const k_names[7] = {
        "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"
    };
    if ((int)wd < 0 || (int)wd > 6) {
        return "???";
    }
    return k_names[(int)wd];
}

BDT_API uint16_t bdt_day_of_year(bdt_date_t d) {
    static const uint16_t k_prefix_common[12] = {
        0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334
    };
    if (!bdt_date_is_valid(d)) {
        return 0u;
    }
    uint16_t doy = (uint16_t)(k_prefix_common[d.month - 1u] + d.day);
    if (d.month > 2u && bdt_is_leap_year(d.year)) {
        doy++;
    }
    return doy;
}

static uint8_t bdt_iso_weeks_in_year(int32_t year) {
    /* An ISO year has 53 weeks iff Jan 1 is Thursday, or Jan 1 is Wednesday in a leap year */
    bdt_weekday_t jan1 = bdt_date_weekday(bdt_date_make(year, 1u, 1u));
    if (jan1 == BDT_THURSDAY || (jan1 == BDT_WEDNESDAY && bdt_is_leap_year(year))) {
        return 53u;
    }
    return 52u;
}

BDT_API bool bdt_iso_week_date(bdt_date_t d,
                               int32_t *out_iso_year,
                               uint8_t *out_iso_week,
                               uint8_t *out_iso_weekday) {
    if (!bdt_date_is_valid(d)) {
        return false;
    }
    bdt_weekday_t wd = bdt_date_weekday(d);
    /* ISO weekday: Monday = 1 .. Sunday = 7 */
    int iso_wd = (wd == BDT_SUNDAY) ? 7 : (int)wd;
    int doy = (int)bdt_day_of_year(d);
    int w = (doy - iso_wd + 10) / 7;
    int32_t iso_year = d.year;

    if (w < 1) {
        iso_year = d.year - 1;
        w = (int)bdt_iso_weeks_in_year(iso_year);
    } else if (w > (int)bdt_iso_weeks_in_year(d.year)) {
        iso_year = d.year + 1;
        w = 1;
    }

    if (out_iso_year)    *out_iso_year    = iso_year;
    if (out_iso_week)    *out_iso_week    = (uint8_t)w;
    if (out_iso_weekday) *out_iso_weekday = (uint8_t)iso_wd;
    return true;
}

BDT_API bdt_date_t bdt_end_of_month(int32_t year, uint8_t month) {
    return bdt_date_make(year, month, bdt_days_in_month(year, month));
}

BDT_API bool bdt_nth_weekday_of_month(int32_t year,
                                      uint8_t month,
                                      bdt_weekday_t wd,
                                      int nth,
                                      bdt_date_t *out) {
    if (!out || month < 1u || month > 12u || (int)wd < 0 || (int)wd > 6) {
        return false;
    }
    uint8_t dim = bdt_days_in_month(year, month);
    if (nth == -1) {
        /* Last occurrence of `wd` in the month */
        bdt_date_t last = bdt_date_make(year, month, dim);
        bdt_weekday_t last_wd = bdt_date_weekday(last);
        int back = ((int)last_wd - (int)wd + 7) % 7;
        *out = bdt_date_make(year, month, (uint8_t)(dim - (uint8_t)back));
        return true;
    }
    if (nth < 1 || nth > 5) {
        return false;
    }
    bdt_weekday_t first_wd = bdt_date_weekday(bdt_date_make(year, month, 1u));
    int delta = ((int)wd - (int)first_wd + 7) % 7;
    int day = 1 + delta + (nth - 1) * 7;
    if (day > (int)dim) {
        return false;
    }
    *out = bdt_date_make(year, month, (uint8_t)day);
    return true;
}

BDT_API bdt_date_t bdt_next_weekday(bdt_date_t d, bdt_weekday_t target_wd) {
    bdt_weekday_t cur = bdt_date_weekday(d);
    int delta = ((int)target_wd - (int)cur + 7) % 7;
    return bdt_date_add_days(d, (int64_t)delta);
}

BDT_API bdt_date_t bdt_prev_weekday(bdt_date_t d, bdt_weekday_t target_wd) {
    bdt_weekday_t cur = bdt_date_weekday(d);
    int delta = ((int)cur - (int)target_wd + 7) % 7;
    return bdt_date_add_days(d, -(int64_t)delta);
}

BDT_API bdt_date_t bdt_date_add_days(bdt_date_t d, int64_t delta_days) {
    return bdt_civil_from_days(bdt_days_from_civil(d) + delta_days);
}

BDT_API int64_t bdt_date_diff_days(bdt_date_t a, bdt_date_t b) {
    return bdt_days_from_civil(a) - bdt_days_from_civil(b);
}

BDT_API bdt_date_t bdt_date_add_months_eom(bdt_date_t d, int32_t delta_months, bool preserve_eom) {
    bool was_eom = preserve_eom && (d.day == bdt_days_in_month(d.year, d.month));
    int64_t total_m = (int64_t)d.year * 12LL + ((int64_t)d.month - 1LL) + (int64_t)delta_months;
    int64_t rem_m = 0;
    int64_t new_y = bdt_floor_div(total_m, 12LL, &rem_m);
    uint8_t new_m = (uint8_t)(rem_m + 1LL);
    uint8_t dim   = bdt_days_in_month((int32_t)new_y, new_m);
    uint8_t new_d = (was_eom || d.day > dim) ? dim : d.day;
    return bdt_date_make((int32_t)new_y, new_m, new_d);
}

BDT_API bdt_date_t bdt_date_add_months(bdt_date_t d, int32_t delta_months) {
    return bdt_date_add_months_eom(d, delta_months, false);
}

BDT_API bdt_date_t bdt_date_add_years(bdt_date_t d, int32_t delta_years) {
    int32_t new_y = d.year + delta_years;
    uint8_t dim   = bdt_days_in_month(new_y, d.month);
    uint8_t new_d = (d.day > dim) ? dim : d.day;
    return bdt_date_make(new_y, d.month, new_d);
}

BDT_API int bdt_date_cmp(bdt_date_t a, bdt_date_t b) {
    if (a.year != b.year)   return (a.year < b.year) ? -1 : 1;
    if (a.month != b.month) return (a.month < b.month) ? -1 : 1;
    if (a.day != b.day)     return (a.day < b.day) ? -1 : 1;
    return 0;
}

BDT_API bool bdt_date_eq(bdt_date_t a, bdt_date_t b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

/* --- Duration Helpers --- */

BDT_API bdt_duration_t bdt_dur_normalize(int64_t sec, int64_t nsec) {
    int64_t rem_ns = 0;
    int64_t extra_sec = bdt_floor_div(nsec, BDT_NS_PER_SEC, &rem_ns);
    bdt_duration_t out;
    out.sec  = sec + extra_sec;
    out.nsec = (int32_t)rem_ns;
    return out;
}

BDT_API bdt_duration_t bdt_dur_days(int64_t d) {
    return bdt_dur_normalize(d * BDT_SEC_PER_DAY, 0);
}

BDT_API bdt_duration_t bdt_dur_hours(int64_t h) {
    return bdt_dur_normalize(h * BDT_SEC_PER_HR, 0);
}

BDT_API bdt_duration_t bdt_dur_minutes(int64_t m) {
    return bdt_dur_normalize(m * BDT_SEC_PER_MIN, 0);
}

BDT_API bdt_duration_t bdt_dur_seconds(int64_t s) {
    return bdt_dur_normalize(s, 0);
}

BDT_API bdt_duration_t bdt_dur_millis(int64_t ms) {
    int64_t rem = 0;
    int64_t s = bdt_floor_div(ms, 1000LL, &rem);
    return bdt_dur_normalize(s, rem * BDT_NS_PER_MS);
}

BDT_API bdt_duration_t bdt_dur_micros(int64_t us) {
    int64_t rem = 0;
    int64_t s = bdt_floor_div(us, 1000000LL, &rem);
    return bdt_dur_normalize(s, rem * BDT_NS_PER_US);
}

BDT_API bdt_duration_t bdt_dur_nanos(int64_t ns) {
    return bdt_dur_normalize(0, ns);
}

BDT_API bdt_duration_t bdt_dur_add(bdt_duration_t a, bdt_duration_t b) {
    return bdt_dur_normalize(a.sec + b.sec, (int64_t)a.nsec + (int64_t)b.nsec);
}

BDT_API bdt_duration_t bdt_dur_sub(bdt_duration_t a, bdt_duration_t b) {
    return bdt_dur_normalize(a.sec - b.sec, (int64_t)a.nsec - (int64_t)b.nsec);
}

BDT_API bdt_duration_t bdt_dur_neg(bdt_duration_t d) {
    return bdt_dur_normalize(-d.sec, -(int64_t)d.nsec);
}

BDT_API bdt_duration_t bdt_dur_abs(bdt_duration_t d) {
    return (d.sec < 0) ? bdt_dur_neg(d) : d;
}

BDT_API int bdt_dur_cmp(bdt_duration_t a, bdt_duration_t b) {
    a = bdt_dur_normalize(a.sec, a.nsec);
    b = bdt_dur_normalize(b.sec, b.nsec);
    if (a.sec != b.sec)   return (a.sec < b.sec) ? -1 : 1;
    if (a.nsec != b.nsec) return (a.nsec < b.nsec) ? -1 : 1;
    return 0;
}

BDT_API int64_t bdt_dur_total_seconds(bdt_duration_t d) {
    d = bdt_dur_normalize(d.sec, d.nsec);
    if (d.sec < 0 && d.nsec > 0) {
        return d.sec + 1LL; /* Truncate toward zero: -1.5s == {-2, 5e8} -> -1s */
    }
    return d.sec;
}

BDT_API int64_t bdt_dur_total_millis(bdt_duration_t d) {
    d = bdt_dur_normalize(d.sec, d.nsec);
    if (d.sec < 0 && d.nsec > 0) {
        bdt_duration_t pos = bdt_dur_neg(d);
        return -(pos.sec * 1000LL + (int64_t)(pos.nsec / BDT_NS_PER_MS));
    }
    return d.sec * 1000LL + (int64_t)(d.nsec / BDT_NS_PER_MS);
}

BDT_API int64_t bdt_dur_total_micros(bdt_duration_t d) {
    d = bdt_dur_normalize(d.sec, d.nsec);
    if (d.sec < 0 && d.nsec > 0) {
        bdt_duration_t pos = bdt_dur_neg(d);
        return -(pos.sec * 1000000LL + (int64_t)(pos.nsec / BDT_NS_PER_US));
    }
    return d.sec * 1000000LL + (int64_t)(d.nsec / BDT_NS_PER_US);
}

BDT_API int64_t bdt_dur_total_nanos(bdt_duration_t d) {
    d = bdt_dur_normalize(d.sec, d.nsec);
    return d.sec * BDT_NS_PER_SEC + (int64_t)d.nsec;
}

/* --- Instant & Civil Date-Time Conversions (Zero Global TZ State) --- */

BDT_API bdt_instant_t bdt_instant_make(int64_t epoch_sec, int64_t nsec) {
    bdt_duration_t n = bdt_dur_normalize(epoch_sec, nsec);
    bdt_instant_t t;
    t.epoch_sec = n.sec;
    t.nsec      = n.nsec;
    return t;
}

BDT_API bdt_instant_t bdt_instant_now_utc(void) {
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) == TIME_UTC) {
        return bdt_instant_make((int64_t)ts.tv_sec, (int64_t)ts.tv_nsec);
    }
    return bdt_instant_make((int64_t)time(NULL), 0);
}

BDT_API bdt_instant_t bdt_instant_add(bdt_instant_t t, bdt_duration_t d) {
    return bdt_instant_make(t.epoch_sec + d.sec, (int64_t)t.nsec + (int64_t)d.nsec);
}

BDT_API bdt_duration_t bdt_instant_diff(bdt_instant_t a, bdt_instant_t b) {
    return bdt_dur_normalize(a.epoch_sec - b.epoch_sec, (int64_t)a.nsec - (int64_t)b.nsec);
}

BDT_API int bdt_instant_cmp(bdt_instant_t a, bdt_instant_t b) {
    a = bdt_instant_make(a.epoch_sec, a.nsec);
    b = bdt_instant_make(b.epoch_sec, b.nsec);
    if (a.epoch_sec != b.epoch_sec) return (a.epoch_sec < b.epoch_sec) ? -1 : 1;
    if (a.nsec != b.nsec)           return (a.nsec < b.nsec) ? -1 : 1;
    return 0;
}

BDT_API bool bdt_datetime_is_valid(const bdt_datetime_t *dt) {
    if (!dt || !bdt_date_is_valid(dt->date)) {
        return false;
    }
    if (dt->hour > 23u || dt->minute > 59u || dt->second > 60u) {
        return false;
    }
    if (dt->nanosecond >= (uint32_t)BDT_NS_PER_SEC) {
        return false;
    }
    if (dt->has_tz && (dt->tz_offset_min < -1439 || dt->tz_offset_min > 1439)) {
        return false;
    }
    return true;
}

BDT_API bool bdt_datetime_to_instant(const bdt_datetime_t *dt, bdt_instant_t *out_utc) {
    if (!out_utc || !bdt_datetime_is_valid(dt)) {
        return false;
    }
    int64_t days = bdt_days_from_civil(dt->date);
    uint8_t clamped_sec = (dt->second == 60u) ? 59u : dt->second;
    int64_t local_sec = days * BDT_SEC_PER_DAY +
                        (int64_t)dt->hour * BDT_SEC_PER_HR +
                        (int64_t)dt->minute * BDT_SEC_PER_MIN +
                        (int64_t)clamped_sec;
    int64_t offset_sec = dt->has_tz ? ((int64_t)dt->tz_offset_min * BDT_SEC_PER_MIN) : 0LL;
    *out_utc = bdt_instant_make(local_sec - offset_sec, (int64_t)dt->nanosecond);
    return true;
}

BDT_API bdt_datetime_t bdt_instant_to_datetime(bdt_instant_t utc, int16_t tz_offset_min) {
    utc = bdt_instant_make(utc.epoch_sec, utc.nsec);
    int64_t local_sec = utc.epoch_sec + (int64_t)tz_offset_min * BDT_SEC_PER_MIN;
    int64_t sec_of_day = 0;
    int64_t epoch_days = bdt_floor_div(local_sec, BDT_SEC_PER_DAY, &sec_of_day);

    bdt_datetime_t dt;
    dt.date          = bdt_civil_from_days(epoch_days);
    dt.hour          = (uint8_t)(sec_of_day / BDT_SEC_PER_HR);
    dt.minute        = (uint8_t)((sec_of_day % BDT_SEC_PER_HR) / BDT_SEC_PER_MIN);
    dt.second        = (uint8_t)(sec_of_day % BDT_SEC_PER_MIN);
    dt.nanosecond    = (uint32_t)utc.nsec;
    dt.tz_offset_min = tz_offset_min;
    dt.has_tz        = true;
    return dt;
}

BDT_API bdt_datetime_t bdt_instant_to_utc(bdt_instant_t utc) {
    return bdt_instant_to_datetime(utc, 0);
}

/* --- ISO-8601 / RFC 3339 Formatting & Parsing --- */

BDT_API int bdt_format_date_iso(bdt_date_t d, char *buf, size_t buf_size) {
    if (!buf || buf_size == 0u || !bdt_date_is_valid(d)) {
        return -1;
    }
    int n;
    if (d.year >= 0 && d.year <= 9999) {
        n = snprintf(buf, buf_size, "%04d-%02u-%02u",
                     (int)d.year, (unsigned)d.month, (unsigned)d.day);
    } else if (d.year < 0 && d.year >= -9999) {
        n = snprintf(buf, buf_size, "-%04d-%02u-%02u",
                     (int)(-d.year), (unsigned)d.month, (unsigned)d.day);
    } else {
        n = snprintf(buf, buf_size, "%+05d-%02u-%02u",
                     (int)d.year, (unsigned)d.month, (unsigned)d.day);
    }
    if (n < 0 || (size_t)n >= buf_size) {
        return -1;
    }
    return n;
}

static bool bdt_parse_fixed_u32(const char *p, size_t digits, uint32_t *out) {
    uint32_t v = 0;
    for (size_t i = 0; i < digits; ++i) {
        if (!bdt_is_digit(p[i])) {
            return false;
        }
        v = v * 10u + (uint32_t)(p[i] - '0');
    }
    *out = v;
    return true;
}

/* Internal prefix parser for ISO date at start of `str[0..len)`, sets `*consumed` */
static bool bdt_parse_date_prefix(const char *str, size_t len, bdt_date_t *out, size_t *consumed) {
    if (!str || !out || len < 8u) {
        return false;
    }
    size_t pos = 0;
    int sign = 1;
    if (str[pos] == '+' || str[pos] == '-') {
        sign = (str[pos] == '-') ? -1 : 1;
        pos++;
    }

    /* Count leading year digits (minimum 4) */
    size_t y_digits = 0;
    while (pos + y_digits < len && bdt_is_digit(str[pos + y_digits])) {
        y_digits++;
    }

    int32_t year = 0;
    uint32_t month = 0;
    uint32_t day = 0;

    if (sign == 1 && y_digits == 8u && pos + 8u == len) {
        /* Basic ISO-8601 compact date: YYYYMMDD (only when entire token is 8 digits) */
        uint32_t y_u = 0;
        if (!bdt_parse_fixed_u32(str + pos, 4u, &y_u) ||
            !bdt_parse_fixed_u32(str + pos + 4u, 2u, &month) ||
            !bdt_parse_fixed_u32(str + pos + 6u, 2u, &day)) {
            return false;
        }
        year = (int32_t)y_u;
        pos += 8u;
    } else {
        if (y_digits < 4u || y_digits > 6u) {
            return false;
        }
        uint32_t y_u = 0;
        if (!bdt_parse_fixed_u32(str + pos, y_digits, &y_u)) {
            return false;
        }
        year = (int32_t)y_u * sign;
        pos += y_digits;

        if (pos + 6u > len || str[pos] != '-' || str[pos + 3u] != '-') {
            return false;
        }
        if (!bdt_parse_fixed_u32(str + pos + 1u, 2u, &month) ||
            !bdt_parse_fixed_u32(str + pos + 4u, 2u, &day)) {
            return false;
        }
        pos += 6u;
    }

    bdt_date_t d = bdt_date_make(year, (uint8_t)month, (uint8_t)day);
    if (!bdt_date_is_valid(d)) {
        return false;
    }
    *out = d;
    if (consumed) {
        *consumed = pos;
    }
    return true;
}

BDT_API bool bdt_parse_date_iso_n(const char *str, size_t len, bdt_date_t *out) {
    size_t consumed = 0;
    if (!bdt_parse_date_prefix(str, len, out, &consumed)) {
        return false;
    }
    return consumed == len;
}

BDT_API bool bdt_parse_date_iso(const char *str, bdt_date_t *out) {
    if (!str) {
        return false;
    }
    return bdt_parse_date_iso_n(str, strlen(str), out);
}

BDT_API int bdt_format_datetime_iso(const bdt_datetime_t *dt,
                                    bdt_frac_precision_t prec,
                                    char *buf,
                                    size_t buf_size) {
    if (!dt || !buf || buf_size == 0u || !bdt_datetime_is_valid(dt)) {
        return -1;
    }
    char date_part[32];
    if (bdt_format_date_iso(dt->date, date_part, sizeof(date_part)) < 0) {
        return -1;
    }

    int frac_digits = (int)prec;
    if (prec == BDT_FRAC_AUTO) {
        if (dt->nanosecond == 0u) {
            frac_digits = 0;
        } else if ((dt->nanosecond % 1000000u) == 0u) {
            frac_digits = 3;
        } else if ((dt->nanosecond % 1000u) == 0u) {
            frac_digits = 6;
        } else {
            frac_digits = 9;
        }
    }

    char frac_part[16];
    frac_part[0] = '\0';
    if (frac_digits == 3) {
        snprintf(frac_part, sizeof(frac_part), ".%03u", (unsigned)(dt->nanosecond / 1000000u));
    } else if (frac_digits == 6) {
        snprintf(frac_part, sizeof(frac_part), ".%06u", (unsigned)(dt->nanosecond / 1000u));
    } else if (frac_digits == 9) {
        snprintf(frac_part, sizeof(frac_part), ".%09u", (unsigned)dt->nanosecond);
    }

    char tz_part[16];
    tz_part[0] = '\0';
    if (dt->has_tz) {
        if (dt->tz_offset_min == 0) {
            tz_part[0] = 'Z';
            tz_part[1] = '\0';
        } else {
            char sign_c = (dt->tz_offset_min < 0) ? '-' : '+';
            int abs_m   = (dt->tz_offset_min < 0) ? -(int)dt->tz_offset_min : (int)dt->tz_offset_min;
            snprintf(tz_part, sizeof(tz_part), "%c%02d:%02d", sign_c, abs_m / 60, abs_m % 60);
        }
    }

    int n = snprintf(buf, buf_size, "%sT%02u:%02u:%02u%s%s",
                     date_part,
                     (unsigned)dt->hour,
                     (unsigned)dt->minute,
                     (unsigned)dt->second,
                     frac_part,
                     tz_part);
    if (n < 0 || (size_t)n >= buf_size) {
        return -1;
    }
    return n;
}

BDT_API bool bdt_parse_datetime_iso_n(const char *str, size_t len, bdt_datetime_t *out) {
    if (!str || !out) {
        return false;
    }

    bdt_datetime_t dt;
    memset(&dt, 0, sizeof(dt));

    size_t pos = 0;
    if (!bdt_parse_date_prefix(str, len, &dt.date, &pos)) {
        return false;
    }

    /* Require date/time separator ('T', 't', or single space ' ') plus HH:MM:SS */
    if (pos >= len || (str[pos] != 'T' && str[pos] != 't' && str[pos] != ' ')) {
        return false;
    }
    pos++;

    if (pos + 8u > len || str[pos + 2u] != ':' || str[pos + 5u] != ':') {
        return false;
    }
    uint32_t hh = 0, mm = 0, ss = 0;
    if (!bdt_parse_fixed_u32(str + pos, 2u, &hh) ||
        !bdt_parse_fixed_u32(str + pos + 3u, 2u, &mm) ||
        !bdt_parse_fixed_u32(str + pos + 6u, 2u, &ss)) {
        return false;
    }
    if (hh > 23u || mm > 59u || ss > 60u) {
        return false;
    }
    dt.hour   = (uint8_t)hh;
    dt.minute = (uint8_t)mm;
    dt.second = (uint8_t)ss;
    pos += 8u;

    /* Optional fractional seconds ('.' or ',' followed by 1..9 digits) */
    if (pos < len && (str[pos] == '.' || str[pos] == ',')) {
        pos++;
        size_t f_digits = 0;
        uint32_t ns = 0;
        uint32_t scale = 100000000u;
        while (pos < len && bdt_is_digit(str[pos])) {
            f_digits++;
            if (f_digits > 9u) {
                return false;
            }
            ns += (uint32_t)(str[pos] - '0') * scale;
            scale /= 10u;
            pos++;
        }
        if (f_digits == 0u) {
            return false;
        }
        dt.nanosecond = ns;
    }

    /* Optional timezone designator ('Z'/'z', '±HH:MM', '±HHMM', or '±HH') */
    if (pos < len) {
        if (str[pos] == 'Z' || str[pos] == 'z') {
            dt.has_tz        = true;
            dt.tz_offset_min = 0;
            pos++;
        } else if (str[pos] == '+' || str[pos] == '-') {
            int tz_sign = (str[pos] == '-') ? -1 : 1;
            pos++;
            uint32_t tz_h = 0, tz_m = 0;
            if (pos + 2u > len || !bdt_parse_fixed_u32(str + pos, 2u, &tz_h)) {
                return false;
            }
            pos += 2u;
            if (pos < len) {
                if (str[pos] == ':') {
                    pos++;
                }
                if (pos + 2u != len || !bdt_parse_fixed_u32(str + pos, 2u, &tz_m)) {
                    return false;
                }
                pos += 2u;
            }
            if (tz_h > 23u || tz_m > 59u) {
                return false;
            }
            dt.has_tz        = true;
            dt.tz_offset_min = (int16_t)(tz_sign * (int)(tz_h * 60u + tz_m));
        } else {
            return false;
        }
    }

    if (pos != len || !bdt_datetime_is_valid(&dt)) {
        return false;
    }
    *out = dt;
    return true;
}

BDT_API bool bdt_parse_datetime_iso(const char *str, bdt_datetime_t *out) {
    if (!str) {
        return false;
    }
    return bdt_parse_datetime_iso_n(str, strlen(str), out);
}

/* --- ISO-8601 Duration Formatting & Parsing (PnDTnHnMn.nS) --- */

BDT_API int bdt_format_duration_iso(bdt_duration_t d, char *buf, size_t buf_size) {
    if (!buf || buf_size == 0u) {
        return -1;
    }
    d = bdt_dur_normalize(d.sec, d.nsec);
    bool neg = (d.sec < 0);
    bdt_duration_t mag = neg ? bdt_dur_neg(d) : d;

    if (mag.sec == 0 && mag.nsec == 0) {
        int n = snprintf(buf, buf_size, "PT0S");
        return (n > 0 && (size_t)n < buf_size) ? n : -1;
    }

    int64_t days = mag.sec / BDT_SEC_PER_DAY;
    int64_t rem  = mag.sec % BDT_SEC_PER_DAY;
    int64_t hrs  = rem / BDT_SEC_PER_HR;
    rem         %= BDT_SEC_PER_HR;
    int64_t mins = rem / BDT_SEC_PER_MIN;
    int64_t secs = rem % BDT_SEC_PER_MIN;

    char tmp[128];
    size_t pos = 0;
    if (neg) {
        tmp[pos++] = '-';
    }
    tmp[pos++] = 'P';
    if (days > 0) {
        pos += (size_t)snprintf(tmp + pos, sizeof(tmp) - pos, "%lldD", (long long)days);
    }
    if (hrs > 0 || mins > 0 || secs > 0 || mag.nsec > 0) {
        tmp[pos++] = 'T';
        if (hrs > 0) {
            pos += (size_t)snprintf(tmp + pos, sizeof(tmp) - pos, "%lldH", (long long)hrs);
        }
        if (mins > 0) {
            pos += (size_t)snprintf(tmp + pos, sizeof(tmp) - pos, "%lldM", (long long)mins);
        }
        if (secs > 0 || mag.nsec > 0) {
            if (mag.nsec == 0) {
                pos += (size_t)snprintf(tmp + pos, sizeof(tmp) - pos, "%lldS", (long long)secs);
            } else {
                char frac[16];
                snprintf(frac, sizeof(frac), "%09d", (int)mag.nsec);
                size_t flen = 9u;
                while (flen > 1u && frac[flen - 1u] == '0') {
                    flen--;
                }
                frac[flen] = '\0';
                pos += (size_t)snprintf(tmp + pos, sizeof(tmp) - pos, "%lld.%sS", (long long)secs, frac);
            }
        }
    }
    tmp[pos] = '\0';
    if (pos + 1u > buf_size) {
        return -1;
    }
    memcpy(buf, tmp, pos + 1u);
    return (int)pos;
}

BDT_API bool bdt_parse_duration_iso(const char *str, bdt_duration_t *out) {
    if (!str || !out) {
        return false;
    }
    size_t pos = 0;
    bool neg = false;
    if (str[pos] == '+' || str[pos] == '-') {
        neg = (str[pos] == '-');
        pos++;
    }
    if (str[pos] != 'P' && str[pos] != 'p') {
        return false;
    }
    pos++;
    if (str[pos] == '\0') {
        return false;
    }

    bool in_time = false;
    bool any_unit = false;
    int64_t total_sec = 0;
    int64_t total_ns  = 0;

    while (str[pos] != '\0') {
        if (!in_time && (str[pos] == 'T' || str[pos] == 't')) {
            in_time = true;
            pos++;
            if (str[pos] == '\0') {
                return false; /* Trailing 'T' without time component */
            }
            continue;
        }

        if (!bdt_is_digit(str[pos])) {
            return false;
        }
        int64_t val = 0;
        while (bdt_is_digit(str[pos])) {
            val = val * 10LL + (int64_t)(str[pos] - '0');
            pos++;
        }

        int64_t frac_ns = 0;
        bool has_frac = false;
        if (str[pos] == '.' || str[pos] == ',') {
            has_frac = true;
            pos++;
            if (!bdt_is_digit(str[pos])) {
                return false;
            }
            int64_t scale = 100000000LL;
            size_t f_digits = 0;
            while (bdt_is_digit(str[pos])) {
                f_digits++;
                if (f_digits > 9u) {
                    return false;
                }
                frac_ns += (int64_t)(str[pos] - '0') * scale;
                scale /= 10LL;
                pos++;
            }
        }

        char unit = str[pos];
        if (unit == '\0') {
            return false;
        }
        pos++;
        any_unit = true;

        if (!in_time) {
            if (has_frac) {
                return false;
            }
            if (unit == 'W' || unit == 'w') {
                total_sec += val * 7LL * BDT_SEC_PER_DAY;
            } else if (unit == 'D' || unit == 'd') {
                total_sec += val * BDT_SEC_PER_DAY;
            } else {
                return false;
            }
        } else {
            if (unit == 'H' || unit == 'h') {
                if (has_frac) return false;
                total_sec += val * BDT_SEC_PER_HR;
            } else if (unit == 'M' || unit == 'm') {
                if (has_frac) return false;
                total_sec += val * BDT_SEC_PER_MIN;
            } else if (unit == 'S' || unit == 's') {
                total_sec += val;
                total_ns  += frac_ns;
            } else {
                return false;
            }
        }
    }

    if (!any_unit) {
        return false;
    }
    bdt_duration_t d = bdt_dur_normalize(total_sec, total_ns);
    *out = neg ? bdt_dur_neg(d) : d;
    return true;
}
/* --- End bdt.c --- */

#ifdef __cplusplus
}
#endif

#endif /* BDT_IMPLEMENTATION_INCLUDED */
#endif /* BDT_IMPLEMENTATION */
