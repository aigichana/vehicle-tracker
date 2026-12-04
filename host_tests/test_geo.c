#include <string.h>

#include "geo.h"
#include "unity.h"

#define NBO_LAT -1.286389
#define NBO_LON 36.817223
#define M_PER_DEG_LAT 111194.93 /* 2*pi*6371000/360 */

void setUp(void) {}
void tearDown(void) {}

static double north_of_nbo(double metres)
{
    return NBO_LAT + metres / M_PER_DEG_LAT;
}

static void test_distance(void)
{
    TEST_ASSERT_DOUBLE_WITHIN(0.5, M_PER_DEG_LAT, geo_distance_m(0, 0, 1, 0));
    TEST_ASSERT_DOUBLE_WITHIN(0.5, M_PER_DEG_LAT, geo_distance_m(0, 0, 0, 1)); /* equator */
    TEST_ASSERT_DOUBLE_WITHIN(0.001, 0.0, geo_distance_m(NBO_LAT, NBO_LON, NBO_LAT, NBO_LON));
    TEST_ASSERT_DOUBLE_WITHIN(0.5, 500.0, geo_distance_m(NBO_LAT, NBO_LON, north_of_nbo(500), NBO_LON));
    /* Nairobi -> Mombasa, roughly 440 km in a straight line */
    TEST_ASSERT_DOUBLE_WITHIN(5000.0, 440000.0, geo_distance_m(NBO_LAT, NBO_LON, -4.043477, 39.668206));
    /* Across the antimeridian is short, not half the planet */
    TEST_ASSERT_DOUBLE_WITHIN(0.5, 2 * M_PER_DEG_LAT * 0.1, geo_distance_m(0, 179.9, 0, -179.9));
}

static void test_fence_exit_and_return_with_hysteresis(void)
{
    geofence_t g;
    geofence_set(&g, NBO_LAT, NBO_LON, 500.0f, 30.0f);

    TEST_ASSERT_EQUAL(GEOFENCE_NONE, geofence_update(&g, NBO_LAT, NBO_LON));
    TEST_ASSERT_TRUE(g.inside);
    TEST_ASSERT_EQUAL(GEOFENCE_NONE, geofence_update(&g, north_of_nbo(520), NBO_LON)); /* jitter band */
    TEST_ASSERT_EQUAL(GEOFENCE_EXITED, geofence_update(&g, north_of_nbo(540), NBO_LON));
    TEST_ASSERT_EQUAL(GEOFENCE_NONE, geofence_update(&g, north_of_nbo(2000), NBO_LON));
    TEST_ASSERT_EQUAL(GEOFENCE_NONE, geofence_update(&g, north_of_nbo(510), NBO_LON));
    TEST_ASSERT_EQUAL(GEOFENCE_ENTERED, geofence_update(&g, north_of_nbo(490), NBO_LON));
    TEST_ASSERT_EQUAL(GEOFENCE_NONE, geofence_update(&g, north_of_nbo(520), NBO_LON));
}

static void test_fence_first_check_outside_reports_exit(void)
{
    geofence_t g;
    geofence_set(&g, NBO_LAT, NBO_LON, 500.0f, 30.0f);
    TEST_ASSERT_EQUAL(GEOFENCE_EXITED, geofence_update(&g, north_of_nbo(1000), NBO_LON));
    TEST_ASSERT_EQUAL(GEOFENCE_NONE, geofence_update(&g, north_of_nbo(1000), NBO_LON));
}

static void test_disabled_fence_is_silent(void)
{
    geofence_t g;
    geofence_set(&g, NBO_LAT, NBO_LON, 500.0f, 30.0f);
    geofence_disable(&g);
    TEST_ASSERT_EQUAL(GEOFENCE_NONE, geofence_update(&g, 10.0, 10.0));
}

static void test_format_coordinates_and_link(void)
{
    char s[64];
    geo_format_coord(NBO_LAT, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("-1.286389", s);
    geo_format_coord(-0.0000004, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("0.000000", s);
    geo_format_coord(-179.9999999, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("-180.000000", s);
    geo_format_coord(0.5, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("0.500000", s);

    geo_format_link(NBO_LAT, NBO_LON, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("https://maps.google.com/?q=-1.286389,36.817223", s);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_distance);
    RUN_TEST(test_fence_exit_and_return_with_hysteresis);
    RUN_TEST(test_fence_first_check_outside_reports_exit);
    RUN_TEST(test_disabled_fence_is_silent);
    RUN_TEST(test_format_coordinates_and_link);
    return UNITY_END();
}
