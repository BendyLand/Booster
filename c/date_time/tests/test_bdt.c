#ifdef USE_SINGLE_HEADER
#  define BDT_HEADER_ONLY
#  include "bdt.h"
#else
#  include "bdt.h"
#endif

#include <stdio.h>
#include <string.h>

static int g_checks = 0;
static int g_failed = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        g_checks++;                                                            \
        if (!(expr)) {                                                         \
            g_failed++;                                                        \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, #expr);  \
        }                                                                      \
    } while (0)

static void test_civil_calendar_bijection_and_leap_years(void) {
    /* Century leap-year rules */
    CHECK(!bdt_is_leap_year(1900));
    CHECK(bdt_is_leap_year(2000));
    CHECK(!bdt_is_leap_year(2100));
    CHECK(bdt_is_leap_year(2400));
    CHECK(bdt_is_leap_year(2024));
    CHECK(!bdt_is_leap_year(2025));
    CHECK(bdt_is_leap_year(0));    /* 1 BCE in proleptic Gregorian */
    CHECK(bdt_is_leap_year(-400));
    CHECK(!bdt_is_leap_year(-100));

    CHECK(bdt_days_in_year(2024) == 366u);
    CHECK(bdt_days_in_year(2025) == 365u);
    CHECK(bdt_days_in_month(2024, 2u) == 29u);
    CHECK(bdt_days_in_month(2025, 2u) == 28u);
    CHECK(bdt_days_in_month(2025, 0u) == 0u);
    CHECK(bdt_days_in_month(2025, 13u) == 0u);

    CHECK(bdt_date_is_valid(bdt_date_make(2024, 2u, 29u)));
    CHECK(!bdt_date_is_valid(bdt_date_make(2023, 2u, 29u)));
    CHECK(!bdt_date_is_valid(bdt_date_make(2100, 2u, 29u)));

    /* Anchor points */
    CHECK(bdt_days_from_civil(bdt_date_make(1970, 1u, 1u)) == 0LL);
    CHECK(bdt_days_from_civil(bdt_date_make(1969, 12u, 31u)) == -1LL);
    CHECK(bdt_days_from_civil(bdt_date_make(1970, 1u, 2u)) == 1LL);
    CHECK(bdt_date_weekday(bdt_date_make(1970, 1u, 1u)) == BDT_THURSDAY);
    CHECK(strcmp(bdt_weekday_short_name(BDT_THURSDAY), "Thu") == 0);

    /* Sweep 200,000 consecutive days from ~1696 CE through ~2243 CE + BC range */
    bdt_date_t prev = bdt_civil_from_days(-100001LL);
    for (int64_t z = -100000LL; z <= 100000LL; z += 17LL) {
        bdt_date_t d = bdt_civil_from_days(z);
        CHECK(bdt_date_is_valid(d));
        CHECK(bdt_days_from_civil(d) == z);
        CHECK(bdt_date_cmp(prev, d) < 0);
        prev = d;
    }

    /* Negative proleptic BC dates */
    for (int64_t z = -800000LL; z <= -700000LL; z += 397LL) {
        bdt_date_t d = bdt_civil_from_days(z);
        CHECK(bdt_date_is_valid(d));
        CHECK(bdt_days_from_civil(d) == z);
    }
}

static void test_weekdays_iso_weeks_and_arithmetic(void) {
    /* Known historical dates */
    CHECK(bdt_date_weekday(bdt_date_make(2000, 1u, 1u)) == BDT_SATURDAY);
    CHECK(bdt_date_weekday(bdt_date_make(1776, 7u, 4u)) == BDT_THURSDAY);
    CHECK(bdt_date_weekday(bdt_date_make(1969, 7u, 20u)) == BDT_SUNDAY);
    CHECK(bdt_date_weekday(bdt_date_make(2026, 12u, 14u)) == BDT_MONDAY);

    CHECK(bdt_day_of_year(bdt_date_make(2024, 1u, 1u)) == 1u);
    CHECK(bdt_day_of_year(bdt_date_make(2024, 3u, 1u)) == 61u);
    CHECK(bdt_day_of_year(bdt_date_make(2025, 3u, 1u)) == 60u);
    CHECK(bdt_day_of_year(bdt_date_make(2024, 12u, 31u)) == 366u);
    CHECK(bdt_day_of_year(bdt_date_make(2025, 12u, 31u)) == 365u);

    /* ISO-8601 week boundary vectors */
    int32_t iy = 0;
    uint8_t iw = 0, iwd = 0;
    /* 2019-12-30 (Mon) -> 2020-W01-1 */
    CHECK(bdt_iso_week_date(bdt_date_make(2019, 12u, 30u), &iy, &iw, &iwd));
    CHECK(iy == 2020 && iw == 1u && iwd == 1u);
    /* 2021-01-01 (Fri) -> 2020-W53-5 */
    CHECK(bdt_iso_week_date(bdt_date_make(2021, 1u, 1u), &iy, &iw, &iwd));
    CHECK(iy == 2020 && iw == 53u && iwd == 5u);
    /* 2021-01-03 (Sun) -> 2020-W53-7 */
    CHECK(bdt_iso_week_date(bdt_date_make(2021, 1u, 3u), &iy, &iw, &iwd));
    CHECK(iy == 2020 && iw == 53u && iwd == 7u);

    /* nth weekday of month: US DST start 2026 (2nd Sunday in March -> 2026-03-08) */
    bdt_date_t dst_start = {0, 0, 0};
    CHECK(bdt_nth_weekday_of_month(2026, 3u, BDT_SUNDAY, 2, &dst_start));
    CHECK(bdt_date_eq(dst_start, bdt_date_make(2026, 3u, 8u)));

    /* EU DST end 2026 (last Sunday in October -> 2026-10-25) */
    bdt_date_t eu_end = {0, 0, 0};
    CHECK(bdt_nth_weekday_of_month(2026, 10u, BDT_SUNDAY, -1, &eu_end));
    CHECK(bdt_date_eq(eu_end, bdt_date_make(2026, 10u, 25u)));

    /* Non-existent 5th Tuesday in Feb 2026 */
    bdt_date_t dummy;
    CHECK(!bdt_nth_weekday_of_month(2026, 2u, BDT_TUESDAY, 5, &dummy));

    /* Next / prev weekday */
    bdt_date_t mon = bdt_date_make(2026, 12u, 14u);
    CHECK(bdt_date_eq(bdt_next_weekday(mon, BDT_MONDAY), mon));
    CHECK(bdt_date_eq(bdt_next_weekday(mon, BDT_FRIDAY), bdt_date_make(2026, 12u, 18u)));
    CHECK(bdt_date_eq(bdt_prev_weekday(mon, BDT_SUNDAY), bdt_date_make(2026, 12u, 13u)));

    /* End-of-month clamping & sticky EOM arithmetic */
    CHECK(bdt_date_eq(bdt_end_of_month(2024, 2u), bdt_date_make(2024, 2u, 29u)));
    CHECK(bdt_date_eq(bdt_date_add_months(bdt_date_make(2024, 1u, 31u), 1),
                      bdt_date_make(2024, 2u, 29u)));
    CHECK(bdt_date_eq(bdt_date_add_months(bdt_date_make(2023, 1u, 31u), 1),
                      bdt_date_make(2023, 2u, 28u)));
    CHECK(bdt_date_eq(bdt_date_add_months_eom(bdt_date_make(2023, 2u, 28u), 1, true),
                      bdt_date_make(2023, 3u, 31u)));
    CHECK(bdt_date_eq(bdt_date_add_months(bdt_date_make(2023, 3u, 15u), -5),
                      bdt_date_make(2022, 10u, 15u)));
    CHECK(bdt_date_eq(bdt_date_add_years(bdt_date_make(2024, 2u, 29u), 1),
                      bdt_date_make(2025, 2u, 28u)));
    CHECK(bdt_date_diff_days(bdt_date_make(2025, 1u, 1u), bdt_date_make(2024, 1u, 1u)) == 366LL);
}

static void test_durations_and_instants(void) {
    /* Negative sub-second normalization & arithmetic (-1.5s + 0.75s == -0.75s) */
    bdt_duration_t d_neg = bdt_dur_millis(-1500);
    CHECK(d_neg.sec == -2LL && d_neg.nsec == 500000000);
    CHECK(bdt_dur_total_seconds(d_neg) == -1LL);
    CHECK(bdt_dur_total_millis(d_neg) == -1500LL);
    CHECK(bdt_dur_total_micros(d_neg) == -1500000LL);
    CHECK(bdt_dur_total_nanos(d_neg) == -1500000000LL);

    bdt_duration_t d_pos = bdt_dur_millis(750);
    bdt_duration_t sum   = bdt_dur_add(d_neg, d_pos);
    CHECK(bdt_dur_total_millis(sum) == -750LL);
    CHECK(bdt_dur_total_millis(bdt_dur_abs(sum)) == 750LL);
    CHECK(bdt_dur_cmp(d_neg, sum) < 0);

    bdt_duration_t combo = bdt_dur_add(bdt_dur_days(2),
                           bdt_dur_add(bdt_dur_hours(3),
                           bdt_dur_add(bdt_dur_minutes(4),
                           bdt_dur_add(bdt_dur_seconds(5),
                           bdt_dur_add(bdt_dur_micros(6), bdt_dur_nanos(7))))));
    CHECK(combo.sec == (2LL * 86400LL + 3LL * 3600LL + 4LL * 60LL + 5LL));
    CHECK(combo.nsec == 6007);
    CHECK(bdt_dur_cmp(bdt_dur_sub(combo, combo), bdt_dur_seconds(0)) == 0);

    /* Instant <-> Datetime across timezone offsets (e.g. 2026-01-01T01:30:00+05:30 -> 2025-12-31T20:00:00Z) */
    bdt_datetime_t ist;
    CHECK(bdt_parse_datetime_iso("2026-01-01T01:30:00.123456789+05:30", &ist));
    CHECK(ist.has_tz && ist.tz_offset_min == 330);
    bdt_instant_t utc_inst;
    CHECK(bdt_datetime_to_instant(&ist, &utc_inst));

    bdt_datetime_t as_utc = bdt_instant_to_utc(utc_inst);
    CHECK(bdt_date_eq(as_utc.date, bdt_date_make(2025, 12u, 31u)));
    CHECK(as_utc.hour == 20u && as_utc.minute == 0u && as_utc.second == 0u);
    CHECK(as_utc.nanosecond == 123456789u);

    /* Convert same instant to US Eastern (-05:00 -> 2025-12-31T15:00:00-05:00) */
    bdt_datetime_t as_est = bdt_instant_to_datetime(utc_inst, -300);
    CHECK(bdt_date_eq(as_est.date, bdt_date_make(2025, 12u, 31u)));
    CHECK(as_est.hour == 15u && as_est.minute == 0u);

    /* Live UTC clock sanity */
    bdt_instant_t now = bdt_instant_now_utc();
    CHECK(now.epoch_sec > 1700000000LL);
    bdt_instant_t later = bdt_instant_add(now, bdt_dur_millis(250));
    CHECK(bdt_instant_cmp(now, later) < 0);
    CHECK(bdt_dur_total_millis(bdt_instant_diff(later, now)) == 250LL);
}

static void test_iso8601_parsing_and_formatting(void) {
    char buf[128];
    bdt_date_t d;

    CHECK(bdt_parse_date_iso("2024-02-29", &d) && bdt_date_eq(d, bdt_date_make(2024, 2u, 29u)));
    CHECK(bdt_parse_date_iso("20240229", &d) && bdt_date_eq(d, bdt_date_make(2024, 2u, 29u)));
    CHECK(bdt_parse_date_iso("-0044-03-15", &d) && bdt_date_eq(d, bdt_date_make(-44, 3u, 15u)));
    CHECK(bdt_format_date_iso(d, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "-0044-03-15") == 0);

    CHECK(!bdt_parse_date_iso("2023-02-29", &d));
    CHECK(!bdt_parse_date_iso("2024-13-01", &d));
    CHECK(!bdt_parse_date_iso("2024-00-10", &d));
    CHECK(!bdt_parse_date_iso("2024-04-31", &d));
    CHECK(!bdt_parse_date_iso("2024/02/29", &d));

    /* Datetime formatting & parsing variations */
    bdt_datetime_t dt;
    CHECK(bdt_parse_datetime_iso("2026-12-14T18:05:30Z", &dt));
    CHECK(dt.has_tz && dt.tz_offset_min == 0 && dt.nanosecond == 0u);
    CHECK(bdt_format_datetime_iso(&dt, BDT_FRAC_AUTO, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "2026-12-14T18:05:30Z") == 0);

    CHECK(bdt_parse_datetime_iso("2026-12-14 18:05:30,5-0400", &dt));
    CHECK(dt.has_tz && dt.tz_offset_min == -240 && dt.nanosecond == 500000000u);
    CHECK(bdt_format_datetime_iso(&dt, BDT_FRAC_MILLIS, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "2026-12-14T18:05:30.500-04:00") == 0);

    /* Naive local datetime (no Z / offset) */
    CHECK(bdt_parse_datetime_iso("2026-07-04T09:15:00.000250", &dt));
    CHECK(!dt.has_tz && dt.nanosecond == 250000u);
    CHECK(bdt_format_datetime_iso(&dt, BDT_FRAC_AUTO, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "2026-07-04T09:15:00.000250") == 0);
    CHECK(bdt_format_datetime_iso(&dt, BDT_FRAC_NANOS, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "2026-07-04T09:15:00.000250000") == 0);

    /* Leap second :60 accepted on parse */
    CHECK(bdt_parse_datetime_iso("2016-12-31T23:59:60Z", &dt));
    CHECK(dt.second == 60u);

    /* Reject malformed ISO-8601 datetimes */
    CHECK(!bdt_parse_datetime_iso("2026-12-14T24:00:00Z", &dt));
    CHECK(!bdt_parse_datetime_iso("2026-12-14T12:60:00Z", &dt));
    CHECK(!bdt_parse_datetime_iso("2026-12-14T12:00:61Z", &dt));
    CHECK(!bdt_parse_datetime_iso("2026-12-14T12:00:00.Z", &dt));
    CHECK(!bdt_parse_datetime_iso("2026-12-14T12:00:00.1234567890Z", &dt));
    CHECK(!bdt_parse_datetime_iso("2026-12-14T12:00:00+24:00", &dt));
    CHECK(!bdt_parse_datetime_iso("2026-12-14T12:00:00+00:60", &dt));
    CHECK(!bdt_parse_datetime_iso("2026-12-14T12:00:00Zextra", &dt));

    /* ISO-8601 durations */
    bdt_duration_t dur;
    CHECK(bdt_parse_duration_iso("P2DT3H4M5.125S", &dur));
    CHECK(dur.sec == (2LL * 86400LL + 3LL * 3600LL + 4LL * 60LL + 5LL));
    CHECK(dur.nsec == 125000000);
    CHECK(bdt_format_duration_iso(dur, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "P2DT3H4M5.125S") == 0);

    CHECK(bdt_parse_duration_iso("-PT0.5S", &dur));
    CHECK(bdt_dur_total_millis(dur) == -500LL);
    CHECK(bdt_format_duration_iso(dur, buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "-PT0.5S") == 0);

    CHECK(bdt_parse_duration_iso("P2W", &dur));
    CHECK(dur.sec == 14LL * 86400LL);

    CHECK(bdt_format_duration_iso(bdt_dur_seconds(0), buf, sizeof(buf)) > 0);
    CHECK(strcmp(buf, "PT0S") == 0);

    CHECK(!bdt_parse_duration_iso("", &dur));
    CHECK(!bdt_parse_duration_iso("P", &dur));
    CHECK(!bdt_parse_duration_iso("PT", &dur));
    CHECK(!bdt_parse_duration_iso("PT1.5H", &dur));
}

int main(void) {
    test_civil_calendar_bijection_and_leap_years();
    test_weekdays_iso_weeks_and_arithmetic();
    test_durations_and_instants();
    test_iso8601_parsing_and_formatting();

    if (g_failed != 0) {
        fprintf(stderr, "FAILED: %d/%d assertions failed.\n", g_failed, g_checks);
        return 1;
    }
    printf("OK: %d/%d assertions passed.\n", g_checks, g_checks);
    return 0;
}
