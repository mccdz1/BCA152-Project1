#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../components/monitoring/include/monitoring.h"

static sensor_reading_t reading(int mv) {
    return (sensor_reading_t){
        .environment_valid = true, .soil_valid = true,
        .temperature_c = 28.5f, .humidity_pct = 65.0f,
        .soil_raw = 3100, .soil_mv = mv,
        .timestamp_unix = 1704067200,
    };
}

static void test_calibration(void) {
    assert(monitoring_mv_to_moisture_pct(2450, 2450, 1150) == 0.0f);
    assert(monitoring_mv_to_moisture_pct(1150, 2450, 1150) == 100.0f);
    assert(monitoring_mv_to_moisture_pct(1800, 2450, 1150) == 50.0f);
    assert(monitoring_mv_to_moisture_pct(590, 600, 700) == 0.0f);
    assert(monitoring_mv_to_moisture_pct(600, 600, 700) == 0.0f);
    assert(monitoring_mv_to_moisture_pct(650, 600, 700) == 50.0f);
    assert(monitoring_mv_to_moisture_pct(700, 600, 700) == 100.0f);
    assert(monitoring_mv_to_moisture_pct(800, 600, 700) == 100.0f);
    assert(monitoring_mv_to_moisture_pct(650, 650, 650) < 0.0f);

    /* With our calibration, 30% and 75% both belong to NORMAL. */
    const int mv[] = {2980, 2597, 2596, 2340, 2020, 2019, 1700};
    const plant_state_t expected[] = {
        PLANT_STATE_DRY, PLANT_STATE_DRY, PLANT_STATE_NORMAL, PLANT_STATE_NORMAL,
        PLANT_STATE_NORMAL, PLANT_STATE_WET, PLANT_STATE_WET
    };
    for (size_t i = 0; i < sizeof(mv) / sizeof(mv[0]); ++i) {
        sensor_reading_t r = reading(mv[i]);
        float pct = monitoring_mv_to_moisture_pct(mv[i], SOIL_DRY_MV, SOIL_WET_MV);
        assert(monitoring_classify(&r, pct) == expected[i]);
    }
    sensor_reading_t valid = reading(2340);
    assert(monitoring_classify(&valid, -1.0f) == PLANT_STATE_SENSOR_FAULT);
    assert(monitoring_classify(&valid, 100.1f) == PLANT_STATE_SENSOR_FAULT);
    assert(monitoring_classify(&valid, NAN) == PLANT_STATE_SENSOR_FAULT);
    assert(monitoring_classify(&valid, INFINITY) == PLANT_STATE_SENSOR_FAULT);
}

static void test_invalid_readings(void) {
    sensor_reading_t r = reading(2340);
    r.environment_valid = false;
    monitoring_validate(&r, 0);
    assert(!r.environment_valid && r.soil_valid);
    assert(monitoring_classify(&r, 50.0f) == PLANT_STATE_SENSOR_FAULT);
    r = reading(2340);
    r.soil_valid = false;
    monitoring_validate(&r, 0);
    assert(r.environment_valid && !r.soil_valid);

    const float invalid_temp[] = {-40.1f, 85.1f, NAN, INFINITY};
    const float invalid_rh[] = {-0.1f, 100.1f, NAN, -INFINITY};
    const int invalid_raw[] = {-1, 0, 4095, 4096};
    for (size_t i = 0; i < 4; ++i) {
        r = reading(2340);
        r.temperature_c = invalid_temp[i];
        monitoring_validate(&r, 0);
        assert(!r.environment_valid && r.soil_valid);
        r = reading(2340);
        r.humidity_pct = invalid_rh[i];
        monitoring_validate(&r, 0);
        assert(!r.environment_valid && r.soil_valid);
        r = reading(2340);
        r.soil_raw = invalid_raw[i];
        monitoring_validate(&r, 0);
        assert(r.environment_valid && !r.soil_valid);
    }
    r = reading(199);
    monitoring_validate(&r, 0);
    assert(!r.soil_valid);
    r = reading(3251);
    monitoring_validate(&r, 0);
    assert(!r.soil_valid);

    r = reading(2340);
    r.sampled_at_sec = 5;
    monitoring_validate(&r, 15);
    assert(r.environment_valid && r.soil_valid);
    monitoring_validate(&r, 16);
    assert(!r.environment_valid && !r.soil_valid);
    r = reading(2340);
    r.sampled_at_sec = 6;
    monitoring_validate(&r, 5);
    assert(!r.environment_valid && !r.soil_valid);
    r = reading(2340);
    r.sampled_at_sec = -1;
    monitoring_validate(&r, 0);
    assert(!r.environment_valid && !r.soil_valid);
}

/* Three successive samples at the normal five-second interval. */
static bool confirm(monitor_ctx_t *ctx, sensor_reading_t r, int64_t start,
                    bool startup, alert_event_t *ev) {
    for (int i = 0; i < 3; ++i) {
        r.sampled_at_sec = start + 5 * i;
        bool sent = monitoring_process_reading(ctx, &r, r.sampled_at_sec, startup, ev);
        if (i == 2) return sent;
        assert(!sent);
    }
    return false;
}

static void test_transitions(void) {
    monitor_ctx_t ctx;
    alert_event_t ev;
    sensor_reading_t normal = reading(2340);
    sensor_reading_t dry = reading(SOIL_DRY_MV);
    sensor_reading_t wet = reading(SOIL_WET_MV);
    monitoring_init(&ctx);
    assert(!confirm(&ctx, normal, 0, false, &ev));
    assert(ctx.confirmed_state == PLANT_STATE_NORMAL);

    /* One failed measurement interrupts a pair of dry samples. */
    dry.sampled_at_sec = 15;
    assert(!monitoring_process_reading(&ctx, &dry, 15, false, &ev));
    dry.sampled_at_sec = 20;
    assert(!monitoring_process_reading(&ctx, &dry, 20, false, &ev));
    sensor_reading_t bad = reading(2340);
    bad.soil_raw = 4095;
    bad.sampled_at_sec = 25;
    assert(!monitoring_process_reading(&ctx, &bad, 25, false, &ev));
    assert(ctx.confirmed_state == PLANT_STATE_NORMAL);
    assert(ctx.candidate_state == PLANT_STATE_SENSOR_FAULT);
    assert(confirm(&ctx, dry, 30, false, &ev));
    assert(ev.prev_state == PLANT_STATE_NORMAL && ev.state == PLANT_STATE_DRY);
    assert(strstr(ev.reason, "NORMAL -> DRY"));
    assert(confirm(&ctx, wet, 45, false, &ev));
    assert(ev.state == PLANT_STATE_WET);
    assert(!confirm(&ctx, dry, 60, false, &ev));
    assert(ctx.confirmed_state == PLANT_STATE_DRY);
    assert(confirm(&ctx, normal, 75, false, &ev));
    assert(strstr(ev.reason, "Recovery to NORMAL from DRY"));
    assert(!confirm(&ctx, wet, 90, false, &ev));
    assert(!confirm(&ctx, normal, 105, false, &ev));
    assert(ctx.confirmed_state == PLANT_STATE_NORMAL);
    assert(!confirm(&ctx, normal, 1200, true, &ev));

    monitoring_init(&ctx);
    assert(confirm(&ctx, normal, 0, true, &ev));
    assert(strstr(ev.reason, "Initial"));
    assert(confirm(&ctx, wet, 15, true, &ev));
    assert(confirm(&ctx, normal, 30, true, &ev));
    assert(strstr(ev.reason, "Recovery to NORMAL from WET"));
}

static void test_reminders(void) {
    monitor_ctx_t ctx;
    monitoring_init(&ctx);
    alert_event_t ev;
    sensor_reading_t dry = reading(SOIL_DRY_MV);
    assert(confirm(&ctx, dry, 0, false, &ev));
    assert(ev.state == PLANT_STATE_DRY && ev.prev_state == PLANT_STATE_UNKNOWN);
    /* A clock sync, then loss of network time, cannot reset the cooldown. */
    dry.timestamp_unix = 2000000000;
    dry.sampled_at_sec = 909;
    assert(!monitoring_process_reading(&ctx, &dry, 909, true, &ev));
    dry.timestamp_unix = 0;
    dry.sampled_at_sec = 910;
    assert(monitoring_process_reading(&ctx, &dry, 910, true, &ev));
    assert(strstr(ev.reason, "Persistent DRY"));
    assert(!confirm(&ctx, dry, 915, true, &ev));
}

static void test_messages(void) {
    monitor_ctx_t ctx;
    monitoring_init(&ctx);
    alert_event_t ev;
    char msg[512];
    assert(confirm(&ctx, reading(SOIL_DRY_MV), 0, true, &ev));
    monitoring_format_message("Plant-01", &ev, msg, sizeof(msg));
    assert(strstr(msg, "Plant-01") && strstr(msg, "DRY") && strstr(msg, ev.reason));
    assert(strstr(msg, "28.5 C") && strstr(msg, "65.0 %") && strstr(msg, "0.0 % (2980 mV)"));
    assert(strstr(msg, "2024-01-01 00:00:00 UTC"));
    monitoring_format_message("Plant-01", &ev, msg, 12);
    assert(msg[0] == '\0');

    sensor_reading_t bad = reading(2340);
    bad.temperature_c = NAN;
    bad.timestamp_unix = 0;
    assert(confirm(&ctx, bad, 15, true, &ev));
    assert(ev.state == PLANT_STATE_SENSOR_FAULT && !ev.environment_valid && ev.soil_valid);
    monitoring_format_message("Plant-01", &ev, msg, sizeof(msg));
    assert(strstr(msg, "Temp: unavailable") && strstr(msg, "Humidity: unavailable"));
    assert(strstr(msg, "50.0 % (2340 mV)") && strstr(msg, "Uptime 25 s"));
    assert(!strstr(msg, "nan"));
    assert(confirm(&ctx, reading(2340), 30, true, &ev));
    assert(strstr(ev.reason, "Recovery to NORMAL from SENSOR_FAULT"));

    monitoring_init(&ctx);
    bad = reading(2340);
    bad.soil_raw = 0;
    assert(confirm(&ctx, bad, 0, false, &ev));
    assert(ev.state == PLANT_STATE_SENSOR_FAULT && ev.environment_valid && !ev.soil_valid);
    monitoring_format_message("Plant-01", &ev, msg, sizeof(msg));
    assert(strstr(msg, "28.5 C") && strstr(msg, "Soil Moisture: unavailable"));
    assert(!strstr(msg, "2340 mV"));

    monitoring_init(&ctx);
    sensor_reading_t stale = reading(2340);
    for (int i = 0; i < 3; ++i) {
        stale.sampled_at_sec = i * 5;
        bool sent = monitoring_process_reading(&ctx, &stale, i * 5 + 11, false, &ev);
        assert(sent == (i == 2));
    }
    assert(!ev.environment_valid && !ev.soil_valid && ev.state == PLANT_STATE_SENSOR_FAULT);
    assert(stale.environment_valid && stale.soil_valid);  /* Caller still owns its input. */
}

static void run_monitoring_tests(void) {
    test_calibration();
    test_invalid_readings();
    test_transitions();
    test_reminders();
    test_messages();
    printf("All monitoring unit tests PASSED!\n");
}

#ifdef ESP_PLATFORM
void app_main(void) {
    run_monitoring_tests();
}
#else
int main(void) {
    run_monitoring_tests();
    return 0;
}
#endif
