/* Replay three measured voltages on a simulated clock. No Wi-Fi or accounts. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "alert_time.h"
#include "encoding.h"

static alert_event_t three_samples(monitor_ctx_t *ctx, int mv, int start) {
    sensor_reading_t sample = {
        .environment_valid = true, .soil_valid = true, .soil_raw = 2048,
        .temperature_c = 28.0f, .humidity_pct = 70.0f, .soil_mv = mv,
    };
    alert_event_t ev = {0};
    for (int i = 0; i < 3; ++i) {
        sample.sampled_at_sec = start + i * 5;
        bool emit = monitoring_process_reading(ctx, &sample, sample.sampled_at_sec, true, &ev);
        assert(emit == (i == 2));
    }
    printf("Replay at %d s | %d mV | %.1f%% | %s\n", start + 10, mv, ev.moisture_pct,
           monitoring_state_str(ev.state));
    return ev;
}

int main(void) {
    const int64_t epoch = 1800000000;
    monitor_ctx_t ctx;
    monitoring_init(&ctx);
    alert_event_t normal = three_samples(&ctx, 2477, 0);
    alert_event_t dry = three_samples(&ctx, 2651, 15);
    alert_event_t wet = three_samples(&ctx, 1081, 30);
    assert(normal.state == PLANT_STATE_NORMAL && dry.state == PLANT_STATE_DRY);
    assert(wet.state == PLANT_STATE_WET && wet.moisture_pct == 100.0f);

    /* Clock unavailable at boot. Preserve each measurement time after reconnect. */
    assert(!alert_prepare_time(&dry, 40, 0));
    assert(alert_seconds_left(&dry, 40) == 75);
    assert(alert_prepare_time(&dry, 60, epoch + 60));
    assert(dry.timestamp_unix == epoch + 25);
    assert(alert_prepare_time(&dry, 62, epoch + 63) && dry.timestamp_unix == epoch + 25);
    assert(!alert_prepare_time(&normal, 100, epoch + 100));
    assert(!alert_prepare_time(&wet, 39, epoch + 39));
    assert(alert_prepare_time(&wet, 129, epoch + 129));
    assert(wet.timestamp_unix == epoch + 40);

    char message[512], escaped[1024];
    monitoring_format_message("Plant-01", &dry, message, sizeof(message));
    assert(strstr(message, "25.7 %") && strstr(message, "NORMAL -> DRY"));
    assert(enc_json_escape(message, escaped, sizeof(escaped)));
    assert(strstr(escaped, "\\n") && !strchr(escaped, '\n'));
    monitoring_init(&ctx);
    assert(ctx.confirmed_state == PLANT_STATE_UNKNOWN);
    puts("Replay passed: acquisition time, expiry, encoding and state reset");
    return 0;
}
