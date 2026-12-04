/**
 * @file trk_commands.c
 * @brief SMS commands and alert texts for the vehicle tracker.
 */
#include "trk_commands.h"

#include <stdio.h>
#include <string.h>

static size_t finish(int n, char *buf, size_t len)
{
    if (n < 0 || len == 0) {
        if (len > 0) {
            buf[0] = '\0';
        }
        return 0;
    }
    return (size_t)n < len ? (size_t)n : len - 1;
}

static trk_cmd_ctx_t *ctx_of(void *user)
{
    return (trk_cmd_ctx_t *)user;
}

/* ---------------------------------------------------------------- handlers */

static bool cmd_loc(int argc, char *argv[], char *reply, size_t len, void *user)
{
    (void)argc;
    (void)argv;
    trk_format_location(ctx_of(user)->trk, reply, len);
    return true;
}

static bool cmd_status(int argc, char *argv[], char *reply, size_t len, void *user)
{
    (void)argc;
    (void)argv;
    trk_format_status(ctx_of(user)->trk, reply, len);
    return true;
}

static bool cmd_track(int argc, char *argv[], char *reply, size_t len, void *user)
{
    trk_cmd_ctx_t *ctx = ctx_of(user);
    const uint32_t min_s = ctx->trk->cfg.track_min_s;
    uint32_t s = 0;
    (void)argc;

    if (sms_cmd_streq_ci(argv[0], "OFF")) {
        trk_set_track(ctx->trk, 0);
        snprintf(reply, len, "OK tracking off");
    } else if (sms_cmd_parse_uint(argv[0], min_s, 86400, &s) && trk_set_track(ctx->trk, s)) {
        snprintf(reply, len, "OK location every %u s", (unsigned)s);
    } else {
        snprintf(reply, len, "ERR use TRACK <%u-86400 seconds> or TRACK OFF", (unsigned)min_s);
        return false;
    }
    ctx->state_dirty = true;
    return true;
}

static bool cmd_fence(int argc, char *argv[], char *reply, size_t len, void *user)
{
    trk_cmd_ctx_t *ctx = ctx_of(user);
    uint32_t m = 0;
    (void)argc;

    if (sms_cmd_streq_ci(argv[0], "OFF")) {
        trk_fence_off(ctx->trk);
        snprintf(reply, len, "OK fence off");
    } else if (!sms_cmd_parse_uint(argv[0], 50, 50000, &m)) {
        snprintf(reply, len, "ERR use FENCE <50-50000 metres> or FENCE OFF");
        return false;
    } else if (!trk_set_fence_here(ctx->trk, (float)m)) {
        snprintf(reply, len, "ERR no GPS fix, cannot set fence. Try again in the open");
        return false;
    } else {
        snprintf(reply, len, "OK alert if vehicle goes more than %u m from here", (unsigned)m);
    }
    ctx->state_dirty = true;
    return true;
}

static bool cmd_guard(int argc, char *argv[], char *reply, size_t len, void *user)
{
    trk_cmd_ctx_t *ctx = ctx_of(user);
    (void)argc;

    if (sms_cmd_streq_ci(argv[0], "ON")) {
        trk_set_guard(ctx->trk, true);
        snprintf(reply, len, "OK guard ON: alert if ignition turns on or vehicle moves");
    } else if (sms_cmd_streq_ci(argv[0], "OFF")) {
        trk_set_guard(ctx->trk, false);
        snprintf(reply, len, "OK guard OFF");
    } else {
        snprintf(reply, len, "ERR use GUARD ON|OFF");
        return false;
    }
    ctx->state_dirty = true;
    return true;
}

static bool cmd_speed(int argc, char *argv[], char *reply, size_t len, void *user)
{
    trk_cmd_ctx_t *ctx = ctx_of(user);
    uint32_t kmh = 0;
    (void)argc;

    if (sms_cmd_streq_ci(argv[0], "OFF")) {
        trk_set_overspeed(ctx->trk, 0.0f);
        snprintf(reply, len, "OK speed alert off");
    } else if (sms_cmd_parse_uint(argv[0], 20, 250, &kmh)) {
        trk_set_overspeed(ctx->trk, (float)kmh);
        snprintf(reply, len, "OK alert above %u km/h", (unsigned)kmh);
    } else {
        snprintf(reply, len, "ERR use SPEED <20-250 km/h> or SPEED OFF");
        return false;
    }
    ctx->state_dirty = true;
    return true;
}

static bool cmd_immob(int argc, char *argv[], char *reply, size_t len, void *user)
{
    trk_cmd_ctx_t *ctx = ctx_of(user);
    trk_t *t = ctx->trk;
    (void)argc;
    (void)argv;

    if (!immob_request(&t->immob)) {
        snprintf(reply, len, "OK immobilizer already ENGAGED");
        return true;
    }
    ctx->state_dirty = true;
    if (!t->last_in.ignition_on) {
        snprintf(reply, len, "OK ignition is off: immobilizer engaging now");
    } else if (t->cfg.immob.ignition_off_only) {
        snprintf(reply, len, "OK immobilizer will engage when the ignition is switched off");
    } else {
        snprintf(reply, len, "OK immobilizer will engage once the vehicle has stopped for %u s "
                             "or the ignition is off. Engine is never cut while moving",
                 (unsigned)t->cfg.immob.stopped_s);
    }
    return true;
}

static bool cmd_resume(int argc, char *argv[], char *reply, size_t len, void *user)
{
    trk_cmd_ctx_t *ctx = ctx_of(user);
    (void)argc;
    (void)argv;

    const bool was_set = ctx->trk->immob.state != IMMOB_RELEASED;
    immob_release(&ctx->trk->immob);
    ctx->state_dirty = true;
    snprintf(reply, len, was_set ? "OK immobilizer released. Vehicle can start"
                                 : "OK immobilizer was not active");
    return true;
}

const sms_cmd_def_t trk_cmd_table[] = {
    {"LOC", 0, 0, false, cmd_loc, "LOC"},
    {"STATUS", 0, 0, false, cmd_status, "STATUS"},
    {"TRACK", 1, 1, false, cmd_track, "TRACK <seconds>|OFF"},
    {"FENCE", 1, 1, false, cmd_fence, "FENCE <metres>|OFF"},
    {"GUARD", 1, 1, false, cmd_guard, "GUARD ON|OFF"},
    {"SPEED", 1, 1, false, cmd_speed, "SPEED <km/h>|OFF"},
    {"IMMOB", 0, 0, true, cmd_immob, "IMMOB <pin>"},
    {"RESUME", 0, 0, true, cmd_resume, "RESUME <pin>"},
};
const size_t trk_cmd_count = sizeof(trk_cmd_table) / sizeof(trk_cmd_table[0]);

/* ------------------------------------------------------------------ alerts */

size_t trk_format_alert(const trk_t *t, uint32_t event, char *buf, size_t len)
{
    char pos[64];
    const int speed = (int)(t->last_speed_kmh + 0.5f);
    int n;

    if (buf == NULL || len == 0) {
        return 0;
    }
    if (t->has_last) {
        geo_format_link(t->last_lat, t->last_lon, pos, sizeof(pos));
    } else {
        snprintf(pos, sizeof(pos), "(no GPS fix)");
    }

    switch (event) {
    case TRK_EVT_FENCE_EXIT:
        n = snprintf(buf, len, "ALERT: vehicle left the %um zone. %s %dkm/h",
                     (unsigned)(t->fence.radius_m + 0.5f), pos, speed);
        break;
    case TRK_EVT_FENCE_ENTER:
        n = snprintf(buf, len, "Vehicle back inside the %um zone. %s",
                     (unsigned)(t->fence.radius_m + 0.5f), pos);
        break;
    case TRK_EVT_OVERSPEED:
        n = snprintf(buf, len, "ALERT: speeding %dkm/h (limit %d). %s",
                     (int)(t->over_max_kmh + 0.5f), (int)(t->cfg.overspeed_kmh + 0.5f), pos);
        break;
    case TRK_EVT_IGNITION_GUARD:
        n = snprintf(buf, len, "ALERT: ignition ON while guard is active. %s Reply IMMOB <pin> to stop it", pos);
        break;
    case TRK_EVT_TOW:
        n = snprintf(buf, len, "ALERT: vehicle moving with ignition OFF (towing?). %s %dkm/h", pos, speed);
        break;
    case TRK_EVT_POWER_LOST:
        n = snprintf(buf, len, "ALERT: tracker lost vehicle power (wire cut or battery removed). "
                               "On backup battery. %s", pos);
        break;
    case TRK_EVT_POWER_RESTORED:
        n = snprintf(buf, len, "Vehicle power restored. %s", pos);
        break;
    case TRK_EVT_BACKUP_LOW:
        n = snprintf(buf, len, "ALERT: tracker backup battery low (%u.%02uV). Tracking will stop soon",
                     (unsigned)(t->last_in.backup_mv / 1000u), (unsigned)((t->last_in.backup_mv % 1000u) / 10u));
        break;
    case TRK_EVT_IMMOB_ENGAGED:
        n = snprintf(buf, len, "Immobilizer ENGAGED: vehicle cannot start. %s Send RESUME <pin> to release", pos);
        break;
    case TRK_EVT_TRACK_REPORT:
        return trk_format_location(t, buf, len);
    default:
        buf[0] = '\0';
        return 0;
    }
    return finish(n, buf, len);
}
