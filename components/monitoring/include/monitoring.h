#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SOIL_DRY_MV               2980
#define SOIL_WET_MV               1700

#define MOISTURE_DRY_MAX_PCT      30.0f
#define MOISTURE_WET_MIN_PCT      75.0f

#define CONFIRM_SAMPLES_REQUIRED  3
#define ALERT_COOLDOWN_SEC        900
#define MONITOR_MAX_AGE_SEC       10

typedef enum {
    PLANT_STATE_UNKNOWN = 0,
    PLANT_STATE_DRY,
    PLANT_STATE_NORMAL,
    PLANT_STATE_WET,
    PLANT_STATE_SENSOR_FAULT
} plant_state_t;

typedef struct {
    bool environment_valid;
    bool soil_valid;
    float temperature_c;
    float humidity_pct;
    int soil_raw;
    int soil_mv;
    int64_t sampled_at_sec;  /* Uptime at acquisition, independent of wall-clock sync. */
    int64_t timestamp_unix;
} sensor_reading_t;

typedef struct {
    plant_state_t state;
    plant_state_t prev_state;
    bool environment_valid;
    bool soil_valid;
    float temperature_c;
    float humidity_pct;
    float moisture_pct;
    int soil_mv;
    int64_t sampled_at_sec;
    int64_t timestamp_unix;
    char reason[64];
} alert_event_t;

typedef struct {
    plant_state_t confirmed_state;
    plant_state_t candidate_state;
    int candidate_count;
    int64_t last_alert_time[PLANT_STATE_SENSOR_FAULT + 1];
} monitor_ctx_t;

void monitoring_init(monitor_ctx_t *ctx);
/* Both now_sec arguments use monotonic uptime. Validation only clears flags. */
void monitoring_validate(sensor_reading_t *r, int64_t now_sec);
/* Convert using either voltage direction. Equal references return -1. */
float monitoring_mv_to_moisture_pct(int mv, int dry_mv, int wet_mv);
plant_state_t monitoring_classify(const sensor_reading_t *r, float moisture_pct);
const char *monitoring_state_str(plant_state_t state);

bool monitoring_process_reading(monitor_ctx_t *ctx,
                                const sensor_reading_t *r,
                                int64_t now_sec,
                                bool allow_startup_report,
                                alert_event_t *out_event);

/* A short buffer yields an empty string so a partial alert cannot be sent. */
void monitoring_format_message(const char *device_id,
                               const alert_event_t *ev,
                               char *buf,
                               size_t buf_len);
