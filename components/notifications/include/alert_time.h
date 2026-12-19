#pragma once
#include "monitoring.h"

#define ALERT_MAX_AGE_SEC 90
#define CLOCK_VALID_FROM 1700000000LL

/* Limit queue residence even if several alerts are waiting on the same outage. */
static inline int alert_seconds_left(const alert_event_t *ev, int64_t uptime) {
    if (ev->sampled_at_sec < 0 || ev->sampled_at_sec > uptime) return 0;
    int64_t age = uptime - ev->sampled_at_sec;
    return age < ALERT_MAX_AGE_SEC ? (int)(ALERT_MAX_AGE_SEC - age) : 0;
}

/* Reconstruct acquisition UTC only when the sample predates SNTP sync. */
static inline bool alert_prepare_time(alert_event_t *ev, int64_t uptime, int64_t utc) {
    if (utc < CLOCK_VALID_FROM || !alert_seconds_left(ev, uptime)) return false;
    if (ev->timestamp_unix < CLOCK_VALID_FROM) {
        ev->timestamp_unix = utc - (uptime - ev->sampled_at_sec);
    }
    return true;
}
