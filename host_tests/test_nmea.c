#include <stdio.h>
#include <string.h>

#include "nmea.h"
#include "unity.h"

/* Reference sentences (checksums verified independently). */
#define RMC_REF   "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A"
#define GGA_REF   "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47"
/* Nairobi CBD: -1.286389, 36.817223 */
#define RMC_NBO   "$GPRMC,071530.00,A,0117.18334,S,03649.03338,E,22.5,90.0,041226,,,A*45"
#define GGA_NBO   "$GNGGA,071530.00,0117.18334,S,03649.03338,E,1,08,0.9,1661.0,M,-14.0,M,,*7F"
#define RMC_VOID  "$GPRMC,071531.00,V,,,,,,,041226,,,N*7F"
#define GSV       "$GPGSV,3,1,11,03,03,111,00,04,15,270,00,06,01,010,00,13,06,292,00*74"

static nmea_fix_t fix;

void setUp(void)
{
    memset(&fix, 0, sizeof(fix));
}

void tearDown(void) {}

/* Independent checksum helper for building test sentences. */
static void with_checksum(const char *body, char *out, size_t len)
{
    unsigned char cs = 0;
    for (const char *p = body; *p; p++) {
        cs ^= (unsigned char)*p;
    }
    snprintf(out, len, "$%s*%02X", body, cs);
}

static void test_checksum(void)
{
    TEST_ASSERT_TRUE(nmea_checksum_ok(RMC_REF));
    TEST_ASSERT_TRUE(nmea_checksum_ok(GGA_REF));
    TEST_ASSERT_TRUE(nmea_checksum_ok("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n"));
    TEST_ASSERT_FALSE(nmea_checksum_ok("$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6B"));
    TEST_ASSERT_FALSE(nmea_checksum_ok("$GPRMC,123519,A,4807.039,N,01131.000,E,022.4,084.4,230394,003.1,W*6A"));
    TEST_ASSERT_FALSE(nmea_checksum_ok("$GPRMC,123519,A"));      /* no checksum */
    TEST_ASSERT_FALSE(nmea_checksum_ok("$GPRMC,123519,A*"));     /* truncated */
    TEST_ASSERT_FALSE(nmea_checksum_ok("GPRMC,123519,A*00"));    /* no $ */
}

static void test_reference_rmc(void)
{
    TEST_ASSERT_EQUAL(NMEA_RMC, nmea_parse(RMC_REF, &fix));
    TEST_ASSERT_TRUE(fix.valid);
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, 48.1173, fix.lat_deg);
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, 11.516667, fix.lon_deg);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 41.48f, fix.speed_kmh); /* 22.4 knots */
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 84.4f, fix.course_deg);
    TEST_ASSERT_TRUE(fix.has_time);
    TEST_ASSERT_EQUAL(12, fix.hour);
    TEST_ASSERT_EQUAL(35, fix.minute);
    TEST_ASSERT_EQUAL(19, fix.second);
    TEST_ASSERT_TRUE(fix.has_date);
    TEST_ASSERT_EQUAL(23, fix.day);
    TEST_ASSERT_EQUAL(3, fix.month);
    TEST_ASSERT_EQUAL(1994, fix.year);
}

static void test_southern_and_eastern_hemispheres(void)
{
    TEST_ASSERT_EQUAL(NMEA_RMC, nmea_parse(RMC_NBO, &fix));
    TEST_ASSERT_TRUE(fix.valid);
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, -1.286389, fix.lat_deg);
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, 36.817223, fix.lon_deg);
    TEST_ASSERT_EQUAL(2026, fix.year);

    char s[NMEA_MAX_LEN];
    with_checksum("GPRMC,000000,A,3352.000,S,15112.000,W,0.0,0.0,010125,,", s, sizeof(s));
    TEST_ASSERT_EQUAL(NMEA_RMC, nmea_parse(s, &fix));
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, -33.866667, fix.lat_deg);
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, -151.2, fix.lon_deg);
}

static void test_gga_quality_fields(void)
{
    TEST_ASSERT_EQUAL(NMEA_GGA, nmea_parse(GGA_NBO, &fix)); /* GN talker */
    TEST_ASSERT_EQUAL(1, fix.fix_quality);
    TEST_ASSERT_EQUAL(8, fix.satellites);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.9f, fix.hdop);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1661.0f, fix.altitude_m);
}

static void test_lost_fix_keeps_last_position_but_marks_invalid(void)
{
    nmea_parse(RMC_NBO, &fix);
    TEST_ASSERT_EQUAL(NMEA_RMC, nmea_parse(RMC_VOID, &fix));
    TEST_ASSERT_FALSE(fix.valid);
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, -1.286389, fix.lat_deg);
    TEST_ASSERT_EQUAL(31, fix.second); /* time still updates */
}

static void test_mode_n_means_invalid_even_with_status_a(void)
{
    char s[NMEA_MAX_LEN];
    with_checksum("GPRMC,071530.00,A,0117.18334,S,03649.03338,E,0.1,0.0,041226,,,N", s, sizeof(s));
    TEST_ASSERT_EQUAL(NMEA_RMC, nmea_parse(s, &fix));
    TEST_ASSERT_FALSE(fix.valid);
}

static void test_bad_checksum_leaves_fix_untouched(void)
{
    nmea_parse(RMC_NBO, &fix);
    TEST_ASSERT_EQUAL(NMEA_BAD_CHECKSUM,
                      nmea_parse("$GPRMC,071532.00,A,0000.00000,N,00000.00000,E,0,0,041226,,,A*00", &fix));
    TEST_ASSERT_DOUBLE_WITHIN(1e-6, -1.286389, fix.lat_deg);
}

static void test_impossible_coordinates_rejected(void)
{
    char s[NMEA_MAX_LEN];
    with_checksum("GPRMC,071530,A,0175.000,S,03649.000,E,0,0,041226,,", s, sizeof(s)); /* 75 minutes */
    nmea_parse(s, &fix);
    TEST_ASSERT_FALSE(fix.valid);
    with_checksum("GPRMC,071530,A,9100.000,N,03649.000,E,0,0,041226,,", s, sizeof(s)); /* 91 degrees */
    nmea_parse(s, &fix);
    TEST_ASSERT_FALSE(fix.valid);
    with_checksum("GPRMC,071530,A,0117.000,X,03649.000,E,0,0,041226,,", s, sizeof(s)); /* bad hemisphere */
    nmea_parse(s, &fix);
    TEST_ASSERT_FALSE(fix.valid);
}

static void test_other_and_malformed_sentences(void)
{
    char s[NMEA_MAX_LEN];
    TEST_ASSERT_EQUAL(NMEA_OTHER, nmea_parse(GSV, &fix));
    with_checksum("GPRMC,071530,A", s, sizeof(s));
    TEST_ASSERT_EQUAL(NMEA_BAD_FORMAT, nmea_parse(s, &fix));
    TEST_ASSERT_EQUAL(NMEA_BAD_FORMAT, nmea_parse("hello", &fix));
    TEST_ASSERT_EQUAL(NMEA_BAD_FORMAT, nmea_parse(NULL, &fix));
}

static void test_stream_reader(void)
{
    nmea_reader_t r = {0};
    /* Noise before the first '$', then a sentence cut off mid-way by the next one. */
    const char *stream = "garbage\r\n" RMC_NBO "\r\n" GSV "\r\n$GPRMC,trunc" GGA_NBO "\r\n";
    nmea_type_t seen[8];
    int n = 0;

    for (const char *p = stream; *p != '\0'; p++) {
        const nmea_type_t t = nmea_feed(&r, *p, &fix);
        if (t != NMEA_NONE && n < 8) {
            seen[n++] = t;
        }
    }
    TEST_ASSERT_EQUAL(3, n);
    TEST_ASSERT_EQUAL(NMEA_RMC, seen[0]);
    TEST_ASSERT_EQUAL(NMEA_OTHER, seen[1]);
    TEST_ASSERT_EQUAL(NMEA_GGA, seen[2]); /* "$GPRMC,trunc" was discarded by the next '$' */
    TEST_ASSERT_TRUE(fix.valid);
    TEST_ASSERT_EQUAL(8, fix.satellites);
}

static void test_reader_drops_overlong_line(void)
{
    nmea_reader_t r = {0};
    nmea_type_t last = NMEA_NONE;
    nmea_feed(&r, '$', &fix);
    for (int i = 0; i < NMEA_MAX_LEN + 10; i++) {
        const nmea_type_t t = nmea_feed(&r, 'A', &fix);
        if (t != NMEA_NONE) {
            last = t;
        }
    }
    TEST_ASSERT_EQUAL(NMEA_BAD_FORMAT, last);
    TEST_ASSERT_EQUAL(NMEA_NONE, nmea_feed(&r, '\n', &fix)); /* ignored until next '$' */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_checksum);
    RUN_TEST(test_reference_rmc);
    RUN_TEST(test_southern_and_eastern_hemispheres);
    RUN_TEST(test_gga_quality_fields);
    RUN_TEST(test_lost_fix_keeps_last_position_but_marks_invalid);
    RUN_TEST(test_mode_n_means_invalid_even_with_status_a);
    RUN_TEST(test_bad_checksum_leaves_fix_untouched);
    RUN_TEST(test_impossible_coordinates_rejected);
    RUN_TEST(test_other_and_malformed_sentences);
    RUN_TEST(test_stream_reader);
    RUN_TEST(test_reader_drops_overlong_line);
    return UNITY_END();
}
