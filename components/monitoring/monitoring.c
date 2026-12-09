#include "monitoring.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

void monitoring_init(monitor_ctx_t *ctx) {
    memset(ctx, 0, sizeof(*ctx));
    ctx->confirmed_state = PLANT_STATE_UNKNOWN;
    ctx->candidate_state = PLANT_STATE_UNKNOWN;
}

float monitoring_mv_to_moisture_pct(int mv, int dry_mv, int wet_mv) {
    if (dry_mv == wet_mv) return -1.0f;
    float pct = (((float)mv - dry_mv) / ((float)wet_mv - dry_mv)) * 100.0f;
    if (pct < 0.0f) pct = 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    return pct;
}

plant_state_t monitoring_classify(const sensor_reading_t *r, float moisture_pct) {
    if (!r || !r->environment_valid || !r->soil_valid || moisture_pct < 0.0f) {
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
    if (!ctx || !r || !out_event) return false;

    float moisture_pct = r->soil_valid
        ? monitoring_mv_to_moisture_pct(r->soil_mv, SOIL_DRY_MV, SOIL_WET_MV)
        : 0.0f;

    plant_state_t instant_state = monitoring_classify(r, moisture_pct);

    if (instant_state == ctx->candidate_state) {
        if (ctx->candidate_count < CONFIRM_SAMPLES_REQUIRED) {
            ctx->candidate_count++;
        }
    } else {
        ctx->candidate_state = instant_state;
        ctx->candidate_count = 1;
    }

    if (ctx->candidate_count < CONFIRM_SAMPLES_REQUIRED) {
        return false;
    }

    bool should_notify = false;
    char reason[64] = {0};
    plant_state_t prev = ctx->confirmed_state;

    if (!ctx->startup_reported && ctx->confirmed_state == PLANT_STATE_UNKNOWN) {
        ctx->confirmed_state = instant_state;
        ctx->startup_reported = true;
        if (allow_startup_report || instant_state != PLANT_STATE_NORMAL) {
            should_notify = true;
            snprintf(reason, sizeof(reason), "Initial status report (%s)",
                     monitoring_state_str(instant_state));
        }
    } else if (instant_state != ctx->confirmed_state) {
        ctx->confirmed_state = instant_state;
        int64_t last_t = ctx->last_alert_time[instant_state];
        if (last_t == 0 || (now_sec - last_t) >= ALERT_COOLDOWN_SEC) {
            should_notify = true;
            if (instant_state == PLANT_STATE_NORMAL &&
                (prev == PLANT_STATE_DRY || prev == PLANT_STATE_WET || prev == PLANT_STATE_SENSOR_FAULT)) {
                snprintf(reason, sizeof(reason), "Recovery to NORMAL from %s",
                         monitoring_state_str(prev));
            } else {
                snprintf(reason, sizeof(reason), "Confirmed transition %s -> %s",
                         monitoring_state_str(prev), monitoring_state_str(instant_state));
            }
        }
    } else if (instant_state == PLANT_STATE_DRY || instant_state == PLANT_STATE_WET ||
               instant_state == PLANT_STATE_SENSOR_FAULT) {
        int64_t last_t = ctx->last_alert_time[instant_state];
        if (last_t != 0 && (now_sec - last_t) >= ALERT_COOLDOWN_SEC) {
            should_notify = true;
            snprintf(reason, sizeof(reason), "Persistent %s reminder (cooldown elapsed)",
                     monitoring_state_str(instant_state));
        }
    }

    if (!should_notify) return false;

    ctx->last_alert_time[instant_state] = now_sec;
    memset(out_event, 0, sizeof(*out_event));
    out_event->state = instant_state;
    out_event->prev_state = prev;
    out_event->temperature_c = r->temperature_c;
    out_event->humidity_pct = r->humidity_pct;
    out_event->moisture_pct = moisture_pct;
    out_event->soil_mv = r->soil_mv;
    out_event->timestamp_unix = r->timestamp_unix;
    snprintf(out_event->reason, sizeof(out_event->reason), "%s", reason);
    return true;
}

void monitoring_format_message(const char *device_id,
                               const alert_event_t *ev,
                               char *buf,
                               size_t buf_len) {
    char time_str[32] = "UNSYNCED";
    if (ev->timestamp_unix > 1700000000) {
        time_t t = (time_t)ev->timestamp_unix;
        struct tm tm_info;
#ifdef _WIN32
        gmtime_s(&tm_info, &t);
#else
        gmtime_r(&t, &tm_info);
#endif
        strftime(time_str, sizeof(time_str), "%Y-%m-%d %H:%M:%S UTC", &tm_info);
    }

    snprintf(buf, buf_len,
             "[%s] Status: %s\n"
             "Reason: %s\n"
             "Temp: %.1f C | Humidity: %.1f %%\n"
             "Soil Moisture: %.1f %% (%d mV)\n"
             "Time: %s",
             device_id,
             monitoring_state_str(ev->state),
             ev->reason,
             ev->temperature_c,
             ev->humidity_pct,
             ev->moisture_pct,
             ev->soil_mv,
             time_str);
}
