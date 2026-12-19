#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "monitoring.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <time.h>

void monitoring_init(monitor_ctx_t *ctx) {
    *ctx = (monitor_ctx_t){0};
    for (int i = 0; i <= PLANT_STATE_SENSOR_FAULT; ++i) {
        ctx->last_alert_time[i] = -1;  /* Uptime 0 is a valid time. */
    }
}

static bool valid_environment(const sensor_reading_t *r) {
    return r->environment_valid &&
           isfinite(r->temperature_c) && r->temperature_c >= -40.0f && r->temperature_c <= 85.0f &&
           isfinite(r->humidity_pct) && r->humidity_pct >= 0.0f && r->humidity_pct <= 100.0f;
}

static bool valid_soil(const sensor_reading_t *r) {
    /* A saturated 12-bit ADC can look plausible after conversion to mV. */
    return r->soil_valid && r->soil_raw > 0 && r->soil_raw < 4095 &&
           r->soil_mv >= 200 && r->soil_mv <= 3250;
}

void monitoring_validate(sensor_reading_t *r, int64_t now_sec) {
    if (!r) return;
    bool fresh = r->sampled_at_sec >= 0 && r->sampled_at_sec <= now_sec &&
                 now_sec - r->sampled_at_sec <= MONITOR_MAX_AGE_SEC;
    r->environment_valid = fresh && valid_environment(r);
    r->soil_valid = fresh && valid_soil(r);
}

float monitoring_mv_to_moisture_pct(int mv, int dry_mv, int wet_mv) {
    if (dry_mv == wet_mv) return -1.0f;
    float pct = 100.0f * ((float)mv - dry_mv) / ((float)wet_mv - dry_mv);
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    return pct;
}

plant_state_t monitoring_classify(const sensor_reading_t *r, float moisture_pct) {
    if (!r || !valid_environment(r) || !valid_soil(r) ||
        !isfinite(moisture_pct) || moisture_pct < 0.0f || moisture_pct > 100.0f) {
        return PLANT_STATE_SENSOR_FAULT;
    }
    if (moisture_pct < MOISTURE_DRY_MAX_PCT) return PLANT_STATE_DRY;
    if (moisture_pct > MOISTURE_WET_MIN_PCT) return PLANT_STATE_WET;
    return PLANT_STATE_NORMAL;
}

const char *monitoring_state_str(plant_state_t state) {
    switch (state) {
        case PLANT_STATE_DRY:          return "DRY";
        case PLANT_STATE_NORMAL:       return "NORMAL";
        case PLANT_STATE_WET:          return "WET";
        case PLANT_STATE_SENSOR_FAULT: return "SENSOR_FAULT";
        default:                       return "UNKNOWN";
    }
}

bool monitoring_process_reading(monitor_ctx_t *ctx,
                                const sensor_reading_t *r,
                                int64_t now_sec,
                                bool allow_startup_report,
                                alert_event_t *out_event) {
    if (!ctx || !r || !out_event || now_sec < 0) return false;
    sensor_reading_t sample = *r;
    monitoring_validate(&sample, now_sec);
    float moisture = sample.soil_valid
        ? monitoring_mv_to_moisture_pct(sample.soil_mv, SOIL_DRY_MV, SOIL_WET_MV)
        : -1.0f;
    plant_state_t state = monitoring_classify(&sample, moisture);

    if (state != ctx->candidate_state) {
        ctx->candidate_state = state;
        ctx->candidate_count = 0;
    }
    if (ctx->candidate_count < CONFIRM_SAMPLES_REQUIRED) ctx->candidate_count++;
    if (ctx->candidate_count < CONFIRM_SAMPLES_REQUIRED) return false;

    plant_state_t prev = ctx->confirmed_state;
    ctx->confirmed_state = state;  /* Track the transition even when its alert is suppressed. */
    bool initial = prev == PLANT_STATE_UNKNOWN;
    if (state == PLANT_STATE_NORMAL && (prev == state || (initial && !allow_startup_report))) {
        return false;
    }
    /* An optional startup NORMAL report must not suppress the first recovery. */
    if (!initial || state != PLANT_STATE_NORMAL) {
        int64_t last = ctx->last_alert_time[state];
        if (last >= 0 && now_sec - last < ALERT_COOLDOWN_SEC) return false;
        ctx->last_alert_time[state] = now_sec;
    }

    *out_event = (alert_event_t){
        .state = state,
        .prev_state = prev,
        .environment_valid = sample.environment_valid,
        .soil_valid = sample.soil_valid,
        .temperature_c = sample.temperature_c,
        .humidity_pct = sample.humidity_pct,
        .moisture_pct = moisture,
        .soil_mv = sample.soil_mv,
        .sampled_at_sec = sample.sampled_at_sec,
        .timestamp_unix = sample.timestamp_unix,
    };
    char *reason = out_event->reason;
    size_t len = sizeof(out_event->reason);
    if (initial) {
        snprintf(reason, len, "Initial status report (%s)", monitoring_state_str(state));
    } else if (prev == state) {
        snprintf(reason, len, "Persistent %s reminder (cooldown elapsed)", monitoring_state_str(state));
    } else if (state == PLANT_STATE_NORMAL) {
        snprintf(reason, len, "Recovery to NORMAL from %s", monitoring_state_str(prev));
    } else {
        snprintf(reason, len, "Confirmed transition %s -> %s",
                 monitoring_state_str(prev), monitoring_state_str(state));
    }
    return true;
}

static void format_sample_time(const alert_event_t *ev, char *buf, size_t len) {
    time_t t = (time_t)ev->timestamp_unix;
    if (ev->timestamp_unix >= 1700000000 && (int64_t)t == ev->timestamp_unix) {
        struct tm utc;
#ifdef _WIN32
        bool converted = gmtime_s(&utc, &t) == 0;
#else
        bool converted = gmtime_r(&t, &utc) != NULL;
#endif
        if (converted && strftime(buf, len, "%Y-%m-%d %H:%M:%S UTC", &utc)) return;
    }
    snprintf(buf, len, "Uptime %" PRId64 " s", ev->sampled_at_sec);
}

void monitoring_format_message(const char *device_id,
                               const alert_event_t *ev,
                               char *buf,
                               size_t buf_len) {
    if (!buf || !buf_len) return;
    buf[0] = '\0';
    if (!ev || !device_id || !*device_id) return;

    char time_str[40];
    char environment[64] = "Temp: unavailable | Humidity: unavailable";
    char soil[40] = "unavailable";
    format_sample_time(ev, time_str, sizeof(time_str));
    if (ev->environment_valid) {
        snprintf(environment, sizeof(environment), "Temp: %.1f C | Humidity: %.1f %%",
                 ev->temperature_c, ev->humidity_pct);
    }
    if (ev->soil_valid) {
        snprintf(soil, sizeof(soil), "%.1f %% (%d mV)", ev->moisture_pct, ev->soil_mv);
    }
    int n = snprintf(buf, buf_len,
                     "[%s] Status: %s\nReason: %s\n%s\nSoil Moisture: %s\nTime: %s",
                     device_id, monitoring_state_str(ev->state), ev->reason,
                     environment, soil, time_str);
    if (n < 0 || (size_t)n >= buf_len) buf[0] = '\0';
}
