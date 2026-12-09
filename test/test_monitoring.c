#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../components/monitoring/include/monitoring.h"

static void run_monitoring_tests(void) {
    assert(monitoring_mv_to_moisture_pct(2450, 2450, 1150) == 0.0f);
    assert(monitoring_mv_to_moisture_pct(1150, 2450, 1150) == 100.0f);
    float mid = monitoring_mv_to_moisture_pct(1800, 2450, 1150);
    assert(mid > 49.0f && mid < 51.0f);
    assert(monitoring_mv_to_moisture_pct(590, 600, 700) == 0.0f);
    assert(monitoring_mv_to_moisture_pct(600, 600, 700) == 0.0f);
    assert(monitoring_mv_to_moisture_pct(650, 600, 700) == 50.0f);
    assert(monitoring_mv_to_moisture_pct(700, 600, 700) == 100.0f);
    assert(monitoring_mv_to_moisture_pct(800, 600, 700) == 100.0f);
    assert(monitoring_mv_to_moisture_pct(650, 650, 650) < 0.0f);

    sensor_reading_t bad = { .environment_valid = false, .soil_valid = true, .soil_mv = 1800 };
    assert(monitoring_classify(&bad, 50.0f) == PLANT_STATE_SENSOR_FAULT);

    monitor_ctx_t ctx;
    monitoring_init(&ctx);
    alert_event_t ev;

    sensor_reading_t dry = {
        .environment_valid = true, .soil_valid = true,
        .temperature_c = 28.5f, .humidity_pct = 65.0f,
        .soil_mv = SOIL_DRY_MV, .timestamp_unix = 1780000000
    };
    assert(monitoring_classify(&dry, -1.0f) == PLANT_STATE_SENSOR_FAULT);
    assert(!monitoring_process_reading(&ctx, &dry, 1780000000, true, &ev));
    assert(!monitoring_process_reading(&ctx, &dry, 1780000005, true, &ev));
    assert(monitoring_process_reading(&ctx, &dry, 1780000010, true, &ev));
    assert(ev.state == PLANT_STATE_DRY);

    /* Suppressed within 900s cooldown */
    assert(!monitoring_process_reading(&ctx, &dry, 1780000300, true, &ev));

    char msg[512];
    monitoring_format_message("Plant-01", &ev, msg, sizeof(msg));
    assert(strstr(msg, "Plant-01") != NULL);
    assert(strstr(msg, "DRY") != NULL);
    assert(strstr(msg, "28.5 C") != NULL);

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
