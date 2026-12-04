#include "immobilizer.h"
#include "unity.h"

static immob_t m;
static immob_inputs_t in;
static bool relay;
static uint32_t events;

void setUp(void)
{
    immob_init(&m, NULL);
    in = (immob_inputs_t){.now_s = 1000, .ignition_on = true, .fix_valid = true, .speed_kmh = 60.0f};
    relay = false;
    events = 0;
}

void tearDown(void) {}

static void run_for(uint32_t seconds)
{
    for (uint32_t i = 0; i < seconds; i++) {
        in.now_s++;
        events |= immob_step(&m, &in, &relay);
    }
}

static void test_never_engages_while_moving(void)
{
    TEST_ASSERT_TRUE(immob_request(&m));
    run_for(3600);
    TEST_ASSERT_EQUAL(IMMOB_PENDING, m.state);
    TEST_ASSERT_FALSE(relay);
    TEST_ASSERT_EQUAL(0, events);
}

static void test_engages_after_stopped_for_30s(void)
{
    immob_request(&m);
    run_for(10);
    in.speed_kmh = 2.0f; /* GPS drift while parked */
    run_for(30);
    TEST_ASSERT_FALSE(relay); /* 29 s of stopped time so far */
    run_for(1);
    TEST_ASSERT_TRUE(relay);
    TEST_ASSERT_EQUAL(IMMOB_ENGAGED, m.state);
    TEST_ASSERT_TRUE(events & IMMOB_EVT_ENGAGED);
}

static void test_traffic_crawl_resets_stopped_timer(void)
{
    immob_request(&m);
    in.speed_kmh = 0.0f;
    run_for(25);
    in.speed_kmh = 12.0f; /* moves off in traffic */
    run_for(1);
    in.speed_kmh = 0.0f;
    run_for(29);
    TEST_ASSERT_FALSE(relay);
    run_for(2);
    TEST_ASSERT_TRUE(relay);
}

static void test_ignition_off_engages_immediately(void)
{
    immob_request(&m);
    in.ignition_on = false;
    in.fix_valid = false; /* even without GPS: engine is off */
    run_for(1);
    TEST_ASSERT_TRUE(relay);
}

static void test_no_gps_with_engine_running_is_not_safe(void)
{
    immob_request(&m);
    in.fix_valid = false;
    in.speed_kmh = 0.0f; /* stale value must not be trusted */
    run_for(600);
    TEST_ASSERT_FALSE(relay);
    in.ignition_on = false;
    run_for(1);
    TEST_ASSERT_TRUE(relay);
}

static void test_already_parked_engages_on_next_step(void)
{
    in.speed_kmh = 0.0f;
    run_for(120); /* parked with engine idling before the request */
    immob_request(&m);
    run_for(1);
    TEST_ASSERT_TRUE(relay);
}

static void test_ignition_off_only_policy(void)
{
    immob_config_t cfg;
    immob_config_default(&cfg);
    cfg.ignition_off_only = true;
    immob_init(&m, &cfg);
    immob_request(&m);
    in.speed_kmh = 0.0f;
    run_for(600);
    TEST_ASSERT_FALSE(relay);
    in.ignition_on = false;
    run_for(1);
    TEST_ASSERT_TRUE(relay);
}

static void test_release_is_immediate(void)
{
    immob_request(&m);
    in.ignition_on = false;
    run_for(1);
    TEST_ASSERT_TRUE(relay);
    immob_release(&m);
    run_for(1);
    TEST_ASSERT_FALSE(relay);
    TEST_ASSERT_EQUAL(IMMOB_RELEASED, m.state);
}

static void test_request_when_engaged_is_a_no_op(void)
{
    immob_request(&m);
    in.ignition_on = false;
    run_for(1);
    TEST_ASSERT_FALSE(immob_request(&m));
    TEST_ASSERT_EQUAL(IMMOB_ENGAGED, m.state);
}

static void test_reboot_while_driving_does_not_cut_engine(void)
{
    /* Tracker browned out and rebooted at 80 km/h with ENGAGED saved in flash. */
    immob_init(&m, NULL);
    immob_restore(&m, IMMOB_ENGAGED);
    in.speed_kmh = 80.0f;
    run_for(1);
    TEST_ASSERT_FALSE(relay);
    TEST_ASSERT_EQUAL(IMMOB_PENDING, m.state);

    in.speed_kmh = 0.0f;
    run_for(31);
    TEST_ASSERT_TRUE(relay); /* re-engages once it is safe */
}

static void test_restore_released(void)
{
    immob_restore(&m, IMMOB_RELEASED);
    in.ignition_on = false;
    run_for(5);
    TEST_ASSERT_FALSE(relay);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_never_engages_while_moving);
    RUN_TEST(test_engages_after_stopped_for_30s);
    RUN_TEST(test_traffic_crawl_resets_stopped_timer);
    RUN_TEST(test_ignition_off_engages_immediately);
    RUN_TEST(test_no_gps_with_engine_running_is_not_safe);
    RUN_TEST(test_already_parked_engages_on_next_step);
    RUN_TEST(test_ignition_off_only_policy);
    RUN_TEST(test_release_is_immediate);
    RUN_TEST(test_request_when_engaged_is_a_no_op);
    RUN_TEST(test_reboot_while_driving_does_not_cut_engine);
    RUN_TEST(test_restore_released);
    return UNITY_END();
}
