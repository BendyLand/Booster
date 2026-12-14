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
