/**
 * @file tracker.h
 * @brief Vehicle tracker logic: alerts, geofence, periodic reports, immobilizer.
 *
 * Pure C. The application parses GPS with nmea_feed(), reads the ignition
 * and power inputs, calls trk_step() about once a second, drives the
 * immobilizer relay from the result, and sends an SMS for each event.
 *
 * Alerts (each sent once per occurrence, debounced):
 *   FENCE_EXIT/ENTER  left / came back into the geofence
 *   OVERSPEED         above the limit for overspeed_s
 *   IGNITION_GUARD    ignition switched on while guard mode is active
 *   TOW               moving with the ignition off (guard mode)
 *   POWER_LOST        vehicle 12 V disappeared (wire cut / battery removed)
 *   BACKUP_LOW        tracker's own battery running out
 *   IMMOB_ENGAGED     immobilizer relay switched on
 *   TRACK_REPORT      periodic location report is due
 *
 * GPS positions are only trusted when the fix is valid, recent
 * (fix_age_s <= fix_timeout_s) and accurate enough (hdop <= max_hdop).
 */
#ifndef TRACKER_H
#define TRACKER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "geo.h"
#include "immobilizer.h"
#include "nmea.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    TRK_EVT_FENCE_EXIT     = 1u << 0,
    TRK_EVT_FENCE_ENTER    = 1u << 1,
    TRK_EVT_OVERSPEED      = 1u << 2,
    TRK_EVT_IGNITION_GUARD = 1u << 3,
    TRK_EVT_TOW            = 1u << 4,
    TRK_EVT_POWER_LOST     = 1u << 5,
    TRK_EVT_POWER_RESTORED = 1u << 6,
    TRK_EVT_BACKUP_LOW     = 1u << 7,
    TRK_EVT_IMMOB_ENGAGED  = 1u << 8,
    TRK_EVT_TRACK_REPORT   = 1u << 9,
};
#define TRK_EVT_ALL 0x3FFu

typedef struct {
    float overspeed_kmh;      /**< 0 = off. */
    uint32_t overspeed_s;     /**< Must stay above the limit this long. */
    float overspeed_hyst_kmh; /**< Drop this far below the limit to re-arm. */
    uint32_t fix_timeout_s;
    float max_hdop;
    float tow_speed_kmh;
    uint32_t tow_s;
    uint16_t backup_low_mv;
    uint32_t track_min_s;     /**< Shortest allowed report interval (SMS cost). */
    int16_t tz_offset_min;    /**< Local time for messages; Kenya (EAT) = +180. */
    float fence_hyst_m;
    immob_config_t immob;
} trk_config_t;

typedef struct {
    uint32_t now_s;      /**< Monotonic seconds. */
    nmea_fix_t fix;      /**< Latest GPS data. */
    uint32_t fix_age_s;  /**< Seconds since the last valid RMC sentence. */
    bool ignition_on;
    bool ext_power;      /**< Vehicle 12 V present. */
    uint16_t backup_mv;  /**< Tracker's backup battery, 0 = unknown. */
} trk_inputs_t;

typedef struct {
    bool relay_on;       /**< Immobilizer relay. */
    uint32_t events;     /**< TRK_EVT_* */
} trk_outputs_t;

/** Tracker state. Treat as read-only outside tracker.c. */
typedef struct {
    trk_config_t cfg;
    immob_t immob;
    geofence_t fence;
    bool guard;
    uint32_t track_interval_s;
    uint32_t next_track_s;
    trk_inputs_t last_in;

    bool fix_ok;
    bool has_last;            /**< Last known good position, kept when GPS is lost. */
    double last_lat, last_lon;
    float last_speed_kmh;
    uint32_t last_fix_s;
    bool last_has_time;
    uint8_t last_hour, last_min; /**< UTC */

    bool over_tracking, over_alerted;
    uint32_t over_since_s;
    float over_max_kmh;
    bool tow_tracking, tow_alerted;
    uint32_t tow_since_s;
    bool prev_known, ign_prev, power_prev;
    bool backup_low;
} trk_t;

void trk_config_default(trk_config_t *cfg);
void trk_init(trk_t *t, const trk_config_t *cfg);
void trk_step(trk_t *t, const trk_inputs_t *in, trk_outputs_t *out);

/** Periodic reports every @p interval_s (0 = off). False if below track_min_s. */
bool trk_set_track(trk_t *t, uint32_t interval_s);
/** Fence centred on the current position. False if there is no good fix. */
bool trk_set_fence_here(trk_t *t, float radius_m);
void trk_fence_off(trk_t *t);
void trk_set_guard(trk_t *t, bool on);
void trk_set_overspeed(trk_t *t, float kmh);

/** Map link + speed + local time, or the last known position if GPS is lost. */
size_t trk_format_location(const trk_t *t, char *buf, size_t len);
/** "Ign OFF | Pwr ext | GPS 8sat | Immob off | Guard ON | Fence 500m in | Track off" */
size_t trk_format_status(const trk_t *t, char *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* TRACKER_H */
