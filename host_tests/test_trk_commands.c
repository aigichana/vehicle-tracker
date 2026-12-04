#include <string.h>

#include "trk_commands.h"
#include "unity.h"

#define OWNER "+254712345678"
#define PIN   "4821"

static trk_t trk;
static trk_cmd_ctx_t cmd_ctx;
static sms_cmd_ctx_t sms;
static char reply[SMS_CMD_MAX_TEXT + 1];
static trk_inputs_t in;
static trk_outputs_t out;
static uint32_t events;

static const char *const k_whitelist[] = {OWNER};

void setUp(void)
{
    trk_init(&trk, NULL);
    cmd_ctx = (trk_cmd_ctx_t){.trk = &trk};
    sms = (sms_cmd_ctx_t){
        .cmds = trk_cmd_table,
        .n_cmds = trk_cmd_count,
        .whitelist = k_whitelist,
        .n_whitelist = 1,
        .pin = PIN,
        .country_code = "254",
        .max_pin_failures = 3,
        .lockout_s = 900,
        .user = &cmd_ctx,
    };
    in = (trk_inputs_t){
        .now_s = 5000,
        .fix = {.valid = true, .lat_deg = -1.286389, .lon_deg = 36.817223, .has_time = true,
                .hour = 7, .minute = 15, .satellites = 7, .hdop = 1.1f},
        .ignition_on = true,
        .ext_power = true,
        .backup_mv = 4000,
    };
    events = 0;
}

void tearDown(void) {}

static sms_cmd_result_t sms_in(const char *text)
{
    return sms_cmd_dispatch(&sms, OWNER, text, in.now_s, reply, sizeof(reply));
}

static void run_for(uint32_t seconds)
{
    for (uint32_t i = 0; i < seconds; i++) {
        in.now_s++;
        trk_step(&trk, &in, &out);
        events |= out.events;
    }
}

static void test_help(void)
{
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("HELP"));
    TEST_ASSERT_EQUAL_STRING("Cmds: LOC STATUS TRACK FENCE GUARD SPEED IMMOB RESUME", reply);
}

static void test_loc_and_status(void)
{
    run_for(1);
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("loc"));
    TEST_ASSERT_EQUAL_STRING("https://maps.google.com/?q=-1.286389,36.817223 0km/h at 10:15", reply);
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("STATUS"));
    TEST_ASSERT_EQUAL_STRING("Ign ON | Pwr ext | GPS 7sat | Immob off | Guard OFF | Fence off | Track off", reply);
}

static void test_immob_requires_pin(void)
{
    TEST_ASSERT_EQUAL(SMS_CMD_ERR_BAD_PIN, sms_in("IMMOB"));
    TEST_ASSERT_EQUAL(SMS_CMD_ERR_BAD_PIN, sms_in("IMMOB 1234"));
    TEST_ASSERT_EQUAL(IMMOB_RELEASED, trk.immob.state);
}

static void test_immob_flow_while_driving(void)
{
    in.fix.speed_kmh = 80.0f;
    run_for(1);
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("IMMOB 4821"));
    TEST_ASSERT_EQUAL_STRING("OK immobilizer will engage once the vehicle has stopped for 30 s or the "
                             "ignition is off. Engine is never cut while moving", reply);
    TEST_ASSERT_TRUE(cmd_ctx.state_dirty);
    run_for(300);
    TEST_ASSERT_FALSE(out.relay_on);

    in.fix.speed_kmh = 0.0f;
    run_for(31);
    TEST_ASSERT_TRUE(out.relay_on);
    TEST_ASSERT_TRUE(events & TRK_EVT_IMMOB_ENGAGED);

    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("IMMOB 4821"));
    TEST_ASSERT_EQUAL_STRING("OK immobilizer already ENGAGED", reply);

    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("RESUME 4821"));
    TEST_ASSERT_EQUAL_STRING("OK immobilizer released. Vehicle can start", reply);
    run_for(1);
    TEST_ASSERT_FALSE(out.relay_on);
}

static void test_immob_with_ignition_off(void)
{
    in.ignition_on = false;
    run_for(1);
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("IMMOB 4821"));
    TEST_ASSERT_EQUAL_STRING("OK ignition is off: immobilizer engaging now", reply);
    run_for(1);
    TEST_ASSERT_TRUE(out.relay_on);
}

static void test_track(void)
{
    TEST_ASSERT_EQUAL(SMS_CMD_ERR_HANDLER, sms_in("TRACK 30"));
    TEST_ASSERT_EQUAL_STRING("ERR use TRACK <60-86400 seconds> or TRACK OFF", reply);
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("TRACK 600"));
    TEST_ASSERT_EQUAL(600, trk.track_interval_s);
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("track off"));
    TEST_ASSERT_EQUAL(0, trk.track_interval_s);
}

static void test_fence(void)
{
    in.fix.valid = false;
    run_for(1);
    TEST_ASSERT_EQUAL(SMS_CMD_ERR_HANDLER, sms_in("FENCE 500"));
    TEST_ASSERT_EQUAL_STRING("ERR no GPS fix, cannot set fence. Try again in the open", reply);

    in.fix.valid = true;
    run_for(1);
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("FENCE 500"));
    TEST_ASSERT_EQUAL_STRING("OK alert if vehicle goes more than 500 m from here", reply);
    TEST_ASSERT_TRUE(trk.fence.enabled);

    TEST_ASSERT_EQUAL(SMS_CMD_ERR_HANDLER, sms_in("FENCE 10"));
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("FENCE OFF"));
    TEST_ASSERT_FALSE(trk.fence.enabled);
}

static void test_guard_and_speed(void)
{
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("GUARD ON"));
    TEST_ASSERT_TRUE(trk.guard);
    TEST_ASSERT_EQUAL(SMS_CMD_ERR_HANDLER, sms_in("GUARD maybe"));
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("SPEED 100"));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, trk.cfg.overspeed_kmh);
    TEST_ASSERT_EQUAL(SMS_CMD_ERR_HANDLER, sms_in("SPEED 5"));
    TEST_ASSERT_EQUAL(SMS_CMD_OK, sms_in("SPEED OFF"));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, trk.cfg.overspeed_kmh);
}

static void test_alert_texts(void)
{
    char s[161];
    run_for(1);
    trk_set_fence_here(&trk, 500.0f);

    trk_format_alert(&trk, TRK_EVT_FENCE_EXIT, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("ALERT: vehicle left the 500m zone. https://maps.google.com/?q=-1.286389,36.817223 0km/h", s);

    trk_format_alert(&trk, TRK_EVT_IMMOB_ENGAGED, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("Immobilizer ENGAGED: vehicle cannot start. https://maps.google.com/?q=-1.286389,36.817223 "
                             "Send RESUME <pin> to release", s);

    trk_format_alert(&trk, TRK_EVT_TRACK_REPORT, s, sizeof(s));
    TEST_ASSERT_EQUAL_STRING("https://maps.google.com/?q=-1.286389,36.817223 0km/h at 10:15", s);

    TEST_ASSERT_EQUAL(0, trk_format_alert(&trk, 1u << 20, s, sizeof(s)));
}

static void test_alerts_without_any_fix(void)
{
    char s[161];
    trk_format_alert(&trk, TRK_EVT_POWER_LOST, s, sizeof(s));
    TEST_ASSERT_NOT_NULL(strstr(s, "(no GPS fix)"));
}

static void test_every_alert_fits_in_one_sms(void)
{
    char s[256];
    /* Worst case: longest coordinates and big numbers. */
    in.fix.lat_deg = -89.999999;
    in.fix.lon_deg = -179.999999;
    in.fix.speed_kmh = 299.0f;
    in.backup_mv = 3999;
    run_for(1);
    trk_set_fence_here(&trk, 50000.0f);
    trk_set_overspeed(&trk, 250.0f);
    trk.over_max_kmh = 299.0f;
    for (uint32_t bit = 1; bit <= TRK_EVT_ALL; bit <<= 1) {
        const size_t n = trk_format_alert(&trk, bit, s, sizeof(s));
        TEST_ASSERT_TRUE_MESSAGE(n > 0 && n <= 160, s);
    }
    trk_format_status(&trk, s, sizeof(s));
    TEST_ASSERT_TRUE_MESSAGE(strlen(s) <= 160, s);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_help);
    RUN_TEST(test_loc_and_status);
    RUN_TEST(test_immob_requires_pin);
    RUN_TEST(test_immob_flow_while_driving);
    RUN_TEST(test_immob_with_ignition_off);
    RUN_TEST(test_track);
    RUN_TEST(test_fence);
    RUN_TEST(test_guard_and_speed);
    RUN_TEST(test_alert_texts);
    RUN_TEST(test_alerts_without_any_fix);
    RUN_TEST(test_every_alert_fits_in_one_sms);
    return UNITY_END();
}
