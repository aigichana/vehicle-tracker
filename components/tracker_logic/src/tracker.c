/**
 * @file tracker.c
 * @brief Vehicle tracker logic. See tracker.h.
 */
#include "tracker.h"

#include <stdio.h>
#include <string.h>

static size_t finish(int n, size_t len)
{
    if (n < 0 || len == 0) {
        return 0;
    }
    return (size_t)n < len ? (size_t)n : len - 1;
}

void trk_config_default(trk_config_t *cfg)
{
    *cfg = (trk_config_t){
        .overspeed_kmh = 0.0f,
        .overspeed_s = 10,
        .overspeed_hyst_kmh = 10.0f,
        .fix_timeout_s = 10,
        .max_hdop = 5.0f,
        .tow_speed_kmh = 10.0f,
        .tow_s = 20,
        .backup_low_mv = 3500,
        .track_min_s = 60,
        .tz_offset_min = 180,
        .fence_hyst_m = 30.0f,
    };
    immob_config_default(&cfg->immob);
}

void trk_init(trk_t *t, const trk_config_t *cfg)
{
    memset(t, 0, sizeof(*t));
    if (cfg != NULL) {
        t->cfg = *cfg;
    } else {
        trk_config_default(&t->cfg);
    }
    immob_init(&t->immob, &t->cfg.immob);
}

static void update_position(trk_t *t, const trk_inputs_t *in)
{
    const nmea_fix_t *f = &in->fix;

    t->fix_ok = f->valid && in->fix_age_s <= t->cfg.fix_timeout_s &&
                (f->hdop <= 0.0f || f->hdop <= t->cfg.max_hdop);
    if (!t->fix_ok) {
        return;
    }
    t->has_last = true;
    t->last_lat = f->lat_deg;
    t->last_lon = f->lon_deg;
    t->last_speed_kmh = f->speed_kmh;
    t->last_fix_s = in->now_s - in->fix_age_s;
    t->last_has_time = f->has_time;
    t->last_hour = f->hour;
    t->last_min = f->minute;
}

static void check_edges(trk_t *t, const trk_inputs_t *in, uint32_t *ev)
{
    if (t->prev_known) {
        if (in->ignition_on && !t->ign_prev && t->guard) {
            *ev |= TRK_EVT_IGNITION_GUARD;
        }
        if (!in->ext_power && t->power_prev) {
            *ev |= TRK_EVT_POWER_LOST;
        }
        if (in->ext_power && !t->power_prev) {
            *ev |= TRK_EVT_POWER_RESTORED;
        }
    }
    t->prev_known = true;
    t->ign_prev = in->ignition_on;
    t->power_prev = in->ext_power;

    /* Backup battery only matters when running on it. */
    if (!in->ext_power && in->backup_mv > 0 && in->backup_mv < t->cfg.backup_low_mv) {
        if (!t->backup_low) {
            t->backup_low = true;
            *ev |= TRK_EVT_BACKUP_LOW;
        }
    } else if (in->ext_power || in->backup_mv >= (uint32_t)t->cfg.backup_low_mv + 100u) {
        t->backup_low = false;
    }
}

static void check_overspeed(trk_t *t, float speed, uint32_t now, uint32_t *ev)
{
    const float limit = t->cfg.overspeed_kmh;

    if (limit <= 0.0f || !t->fix_ok) {
        return;
    }
    if (speed > limit) {
        if (!t->over_tracking) {
            t->over_tracking = true;
            t->over_since_s = now;
            t->over_max_kmh = speed;
        } else if (speed > t->over_max_kmh) {
            t->over_max_kmh = speed;
        }
        if (!t->over_alerted && now - t->over_since_s >= t->cfg.overspeed_s) {
            t->over_alerted = true;
            *ev |= TRK_EVT_OVERSPEED;
        }
    } else if (speed < limit - t->cfg.overspeed_hyst_kmh) {
        t->over_tracking = false; /* clearly slowed down: re-arm */
        t->over_alerted = false;
    } else if (!t->over_alerted) {
        t->over_tracking = false; /* short burst that didn't last: restart timer */
    }
}

static void check_tow(trk_t *t, const trk_inputs_t *in, float speed, uint32_t *ev)
{
    if (t->guard && !in->ignition_on && t->fix_ok && speed > t->cfg.tow_speed_kmh) {
        if (!t->tow_tracking) {
            t->tow_tracking = true;
            t->tow_since_s = in->now_s;
        } else if (!t->tow_alerted && in->now_s - t->tow_since_s >= t->cfg.tow_s) {
            t->tow_alerted = true;
            *ev |= TRK_EVT_TOW;
        }
    } else {
        t->tow_tracking = false;
        t->tow_alerted = false;
    }
}

void trk_step(trk_t *t, const trk_inputs_t *in, trk_outputs_t *out)
{
    const uint32_t now = in->now_s;
    uint32_t ev = 0;

    t->last_in = *in;
    update_position(t, in);
    const float speed = t->fix_ok ? in->fix.speed_kmh : 0.0f;

    check_edges(t, in, &ev);

    if (t->fix_ok) {
        switch (geofence_update(&t->fence, t->last_lat, t->last_lon)) {
        case GEOFENCE_EXITED:  ev |= TRK_EVT_FENCE_EXIT; break;
        case GEOFENCE_ENTERED: ev |= TRK_EVT_FENCE_ENTER; break;
        case GEOFENCE_NONE:
        default:               break;
        }
    }

    check_overspeed(t, speed, now, &ev);
    check_tow(t, in, speed, &ev);

    const immob_inputs_t ii = {
        .now_s = now,
        .ignition_on = in->ignition_on,
        .fix_valid = t->fix_ok,
        .speed_kmh = speed,
    };
    bool relay = false;
    if (immob_step(&t->immob, &ii, &relay) & IMMOB_EVT_ENGAGED) {
        ev |= TRK_EVT_IMMOB_ENGAGED;
    }

    if (t->track_interval_s > 0 && (int32_t)(now - t->next_track_s) >= 0) {
        ev |= TRK_EVT_TRACK_REPORT;
        t->next_track_s = now + t->track_interval_s;
    }

    out->relay_on = relay;
    out->events = ev;
}

bool trk_set_track(trk_t *t, uint32_t interval_s)
{
    if (interval_s != 0 && interval_s < t->cfg.track_min_s) {
        return false;
    }
    t->track_interval_s = interval_s;
    t->next_track_s = t->last_in.now_s; /* first report on the next step */
    return true;
}

bool trk_set_fence_here(trk_t *t, float radius_m)
{
    if (!t->fix_ok || radius_m <= 0.0f) {
        return false;
    }
    geofence_set(&t->fence, t->last_lat, t->last_lon, radius_m, t->cfg.fence_hyst_m);
    return true;
}

void trk_fence_off(trk_t *t)
{
    geofence_disable(&t->fence);
}

void trk_set_guard(trk_t *t, bool on)
{
    t->guard = on;
}

void trk_set_overspeed(trk_t *t, float kmh)
{
    t->cfg.overspeed_kmh = kmh;
    t->over_tracking = false;
    t->over_alerted = false;
}

size_t trk_format_location(const trk_t *t, char *buf, size_t len)
{
    char link[64];

    if (buf == NULL || len == 0) {
        return 0;
    }
    if (!t->has_last) {
        return finish(snprintf(buf, len, "No GPS fix yet. The antenna needs a clear view of the sky"), len);
    }
    geo_format_link(t->last_lat, t->last_lon, link, sizeof(link));

    if (!t->fix_ok) {
        const unsigned age_min = (unsigned)((t->last_in.now_s - t->last_fix_s) / 60u);
        return finish(snprintf(buf, len, "No GPS fix now. Last known %s %u min ago", link, age_min), len);
    }

    char when[16] = "";
    if (t->last_has_time) {
        int m = (int)t->last_hour * 60 + (int)t->last_min + t->cfg.tz_offset_min;
        m = ((m % 1440) + 1440) % 1440;
        snprintf(when, sizeof(when), " at %02d:%02d", m / 60, m % 60);
    }
    return finish(snprintf(buf, len, "%s %dkm/h%s", link, (int)(t->last_speed_kmh + 0.5f), when), len);
}

size_t trk_format_status(const trk_t *t, char *buf, size_t len)
{
    const trk_inputs_t *in = &t->last_in;
    char pwr[16];
    char gps[16];
    char fence[24];
    char track[16];

    if (buf == NULL || len == 0) {
        return 0;
    }
    if (in->ext_power) {
        snprintf(pwr, sizeof(pwr), "ext");
    } else {
        snprintf(pwr, sizeof(pwr), "batt %u.%02uV", (unsigned)(in->backup_mv / 1000u),
                 (unsigned)((in->backup_mv % 1000u) / 10u));
    }
    if (t->fix_ok) {
        snprintf(gps, sizeof(gps), "%usat", (unsigned)in->fix.satellites);
    } else {
        snprintf(gps, sizeof(gps), "no fix");
    }
    if (t->fence.enabled) {
        snprintf(fence, sizeof(fence), "%um %s", (unsigned)(t->fence.radius_m + 0.5f),
                 !t->fence.known ? "?" : (t->fence.inside ? "in" : "OUT"));
    } else {
        snprintf(fence, sizeof(fence), "off");
    }
    if (t->track_interval_s > 0) {
        snprintf(track, sizeof(track), "%us", (unsigned)t->track_interval_s);
    } else {
        snprintf(track, sizeof(track), "off");
    }
    return finish(snprintf(buf, len, "Ign %s | Pwr %s | GPS %s | Immob %s | Guard %s | Fence %s | Track %s",
                           in->ignition_on ? "ON" : "OFF", pwr, gps, immob_state_str(t->immob.state),
                           t->guard ? "ON" : "OFF", fence, track),
                  len);
}
