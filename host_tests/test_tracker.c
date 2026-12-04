#include <string.h>

#include "tracker.h"
#include "unity.h"

#define NBO_LAT -1.286389
#define NBO_LON 36.817223
#define M_PER_DEG_LAT 111194.93

static trk_t t;
static trk_inputs_t in;
static trk_outputs_t out;
static uint32_t events;

void setUp(void)
{
    trk_init(&t, NULL);
    in = (trk_inputs_t){
        .now_s = 10000,
        .fix = {
            .valid = true, .lat_deg = NBO_LAT, .lon_deg = NBO_LON, .speed_kmh = 0.0f,
            .has_time = true, .hour = 7, .minute = 15, .satellites = 9, .hdop = 0.9f,
        },
        .fix_age_s = 0,
        .ignition_on = false,
        .ext_power = true,
        .backup_mv = 4100,
    };
    events = 0;
}

void tearDown(void) {}

static void run_for(uint32_t seconds)
{
    for (uint32_t i = 0; i < seconds; i++) {
        in.now_s++;
        trk_step(&t, &in, &out);
        events |= out.events;
    }
}

static void move_north(double metres)
{
    in.fix.lat_deg = NBO_LAT + metres / M_PER_DEG_LAT;
}

/* --- GPS quality ---------------------------------------------------------- */

static void test_good_fix_is_used(void)
{
    run_for(1);
    TEST_ASSERT_TRUE(t.fix_ok);
    TEST_ASSERT_TRUE(t.has_last);
}

static void test_stale_or_poor_fix_is_ignored(void)
{
    in.fix_age_s = 11;
    run_for(1);
    TEST_ASSERT_FALSE(t.fix_ok);

    in.fix_age_s = 0;
    in.fix.hdop = 12.0f; /* urban canyon: position could be 100 m off */
    run_for(1);
    TEST_ASSERT_FALSE(t.fix_ok);

    in.fix.hdop = 0.0f; /* unknown HDOP (no GGA yet) is allowed */
    run_for(1);
    TEST_ASSERT_TRUE(t.fix_ok);
}

static void test_location_text(void)
{
    char s[161];
    trk_format_location(&t, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("No GPS fix yet. The antenna needs a clear view of the sky", s);

    in.fix.speed_kmh = 42.4f;
    run_for(1);
    trk_format_location(&t, s, sizeof(s));
    /* 07:15 UTC = 10:15 in Kenya */
    TEST_ASSERT_EQUAL_STRING("https://maps.google.com/?q=-1.286389,36.817223 42km/h at 10:15", s);

    in.fix.valid = false;
    run_for(25 * 60);
    trk_format_location(&t, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("No GPS fix now. Last known https://maps.google.com/?q=-1.286389,36.817223 25 min ago", s);
}

static void test_local_time_wraps_past_midnight(void)
{
    char s[161];
    in.fix.hour = 22;
    in.fix.minute = 30;
    run_for(1);
    trk_format_location(&t, s, sizeof(s));
    TEST_ASSERT_NOT_NULL(strstr(s, "at 01:30"));
}

/* --- geofence ------------------------------------------------------------- */

static void test_fence_needs_a_fix(void)
{
    in.fix.valid = false;
    run_for(1);
    TEST_ASSERT_FALSE(trk_set_fence_here(&t, 500.0f));
}

static void test_fence_exit_and_enter_events(void)
{
    run_for(1);
    TEST_ASSERT_TRUE(trk_set_fence_here(&t, 500.0f));
    run_for(5);
    TEST_ASSERT_EQUAL(0, events);

    move_north(600);
    run_for(1);
    TEST_ASSERT_TRUE(events & TRK_EVT_FENCE_EXIT);
    events = 0;
    run_for(60);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_FENCE_EXIT); /* once, not every second */

    move_north(100);
    run_for(1);
    TEST_ASSERT_TRUE(events & TRK_EVT_FENCE_ENTER);
}

static void test_fence_ignores_gps_loss(void)
{
    run_for(1);
    trk_set_fence_here(&t, 500.0f);
    in.fix.valid = false;
    in.fix.lat_deg = 0.0; /* garbage while invalid */
    run_for(30);
    TEST_ASSERT_EQUAL(0, events);
}

/* --- overspeed ------------------------------------------------------------ */

static void test_overspeed_debounced_once_and_rearms(void)
{
    trk_set_overspeed(&t, 100.0f);
    in.fix.speed_kmh = 112.0f;
    run_for(10);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_OVERSPEED);
    in.fix.speed_kmh = 125.0f;
    run_for(1);
    TEST_ASSERT_TRUE(events & TRK_EVT_OVERSPEED);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 125.0f, t.over_max_kmh);

    events = 0;
    in.fix.speed_kmh = 95.0f; /* inside hysteresis band: still the same episode */
    run_for(5);
    in.fix.speed_kmh = 110.0f;
    run_for(30);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_OVERSPEED);

    in.fix.speed_kmh = 80.0f; /* clearly slowed down */
    run_for(1);
    in.fix.speed_kmh = 110.0f;
    run_for(11);
    TEST_ASSERT_TRUE(events & TRK_EVT_OVERSPEED);
}

static void test_short_overtake_is_not_overspeed(void)
{
    trk_set_overspeed(&t, 100.0f);
    in.fix.speed_kmh = 108.0f;
    run_for(8);
    in.fix.speed_kmh = 98.0f;
    run_for(1);
    in.fix.speed_kmh = 108.0f;
    run_for(8);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_OVERSPEED);
}

/* --- guard mode ----------------------------------------------------------- */

static void test_ignition_alert_only_in_guard_mode(void)
{
    run_for(1);
    in.ignition_on = true;
    run_for(1);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_IGNITION_GUARD);

    in.ignition_on = false;
    trk_set_guard(&t, true);
    run_for(1);
    in.ignition_on = true;
    run_for(60);
    TEST_ASSERT_TRUE(events & TRK_EVT_IGNITION_GUARD);
}

static void test_tow_detection(void)
{
    trk_set_guard(&t, true);
    in.fix.speed_kmh = 25.0f; /* moving, ignition off */
    run_for(20);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_TOW);
    run_for(1);
    TEST_ASSERT_TRUE(events & TRK_EVT_TOW);
    events = 0;
    run_for(120);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_TOW);
}

static void test_no_tow_alert_when_guard_off(void)
{
    in.fix.speed_kmh = 25.0f;
    run_for(120);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_TOW);
}

/* --- power ---------------------------------------------------------------- */

static void test_power_cut_and_restore(void)
{
    run_for(1);
    TEST_ASSERT_EQUAL(0, events); /* no alert for the initial state */
    in.ext_power = false;
    run_for(1);
    TEST_ASSERT_TRUE(events & TRK_EVT_POWER_LOST);
    in.ext_power = true;
    run_for(1);
    TEST_ASSERT_TRUE(events & TRK_EVT_POWER_RESTORED);
}

static void test_backup_battery_low_once(void)
{
    in.backup_mv = 3400;
    run_for(10);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_BACKUP_LOW); /* on vehicle power: irrelevant */
    in.ext_power = false;
    run_for(1);
    TEST_ASSERT_TRUE(events & TRK_EVT_BACKUP_LOW);
    events = 0;
    run_for(60);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_BACKUP_LOW);
}

/* --- reports and immobilizer ---------------------------------------------- */

static void test_periodic_reports(void)
{
    TEST_ASSERT_FALSE(trk_set_track(&t, 30)); /* below the 60 s minimum */
    TEST_ASSERT_TRUE(trk_set_track(&t, 300));
    run_for(1);
    TEST_ASSERT_TRUE(out.events & TRK_EVT_TRACK_REPORT); /* first report straight away */

    int reports = 0;
    for (int i = 0; i < 900; i++) {
        run_for(1);
        reports += (out.events & TRK_EVT_TRACK_REPORT) ? 1 : 0;
    }
    TEST_ASSERT_EQUAL(3, reports);

    TEST_ASSERT_TRUE(trk_set_track(&t, 0));
    events = 0;
    run_for(1000);
    TEST_ASSERT_EQUAL(0, events & TRK_EVT_TRACK_REPORT);
}

static void test_immobilizer_through_tracker(void)
{
    in.ignition_on = true;
    in.fix.speed_kmh = 70.0f;
    run_for(1);
    immob_request(&t.immob);
    run_for(60);
    TEST_ASSERT_FALSE(out.relay_on);

    in.fix.speed_kmh = 0.0f;
    run_for(31);
    TEST_ASSERT_TRUE(out.relay_on);
    TEST_ASSERT_TRUE(events & TRK_EVT_IMMOB_ENGAGED);
}

static void test_immobilizer_waits_when_gps_fix_is_stale(void)
{
    in.ignition_on = true;
    in.fix.speed_kmh = 0.0f; /* last value says stopped... */
    in.fix_age_s = 60;       /* ...but it's a minute old */
    immob_request(&t.immob);
    run_for(120);
    TEST_ASSERT_FALSE(out.relay_on);
}

static void test_status_text(void)
{
    char s[161];
    run_for(1);
    trk_set_fence_here(&t, 500.0f);
    trk_set_guard(&t, true);
    run_for(1);
    trk_format_status(&t, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("Ign OFF | Pwr ext | GPS 9sat | Immob off | Guard ON | Fence 500m in | Track off", s);

    in.ext_power = false;
    in.backup_mv = 3870;
    in.fix.valid = false;
    run_for(1);
    trk_format_status(&t, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("Ign OFF | Pwr batt 3.87V | GPS no fix | Immob off | Guard ON | Fence 500m in | Track off", s);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_good_fix_is_used);
    RUN_TEST(test_stale_or_poor_fix_is_ignored);
    RUN_TEST(test_location_text);
    RUN_TEST(test_local_time_wraps_past_midnight);
    RUN_TEST(test_fence_needs_a_fix);
    RUN_TEST(test_fence_exit_and_enter_events);
    RUN_TEST(test_fence_ignores_gps_loss);
    RUN_TEST(test_overspeed_debounced_once_and_rearms);
    RUN_TEST(test_short_overtake_is_not_overspeed);
    RUN_TEST(test_ignition_alert_only_in_guard_mode);
    RUN_TEST(test_tow_detection);
    RUN_TEST(test_no_tow_alert_when_guard_off);
    RUN_TEST(test_power_cut_and_restore);
    RUN_TEST(test_backup_battery_low_once);
    RUN_TEST(test_periodic_reports);
    RUN_TEST(test_immobilizer_through_tracker);
    RUN_TEST(test_immobilizer_waits_when_gps_fix_is_stale);
    RUN_TEST(test_status_text);
    return UNITY_END();
}
