/**
 * @file immobilizer.c
 * @brief Safe immobilizer state machine. See immobilizer.h.
 */
#include "immobilizer.h"

#include <string.h>

void immob_config_default(immob_config_t *cfg)
{
    cfg->max_speed_kmh = 5.0f;
    cfg->stopped_s = 30;
    cfg->ignition_off_only = false;
}

void immob_init(immob_t *m, const immob_config_t *cfg)
{
    memset(m, 0, sizeof(*m));
    if (cfg != NULL) {
        m->cfg = *cfg;
    } else {
        immob_config_default(&m->cfg);
    }
    m->state = IMMOB_RELEASED;
}

void immob_restore(immob_t *m, immob_state_t saved)
{
    m->state = (saved == IMMOB_RELEASED) ? IMMOB_RELEASED : IMMOB_PENDING;
    m->stopped_tracking = false;
}

bool immob_request(immob_t *m)
{
    if (m->state == IMMOB_ENGAGED) {
        return false;
    }
    m->state = IMMOB_PENDING;
    return true;
}

void immob_release(immob_t *m)
{
    m->state = IMMOB_RELEASED;
}

static bool is_stopped(const immob_t *m, const immob_inputs_t *in)
{
    return in->fix_valid && in->speed_kmh <= m->cfg.max_speed_kmh;
}

bool immob_safe_to_engage(const immob_t *m, const immob_inputs_t *in)
{
    if (!in->ignition_on) {
        return true;
    }
    if (m->cfg.ignition_off_only) {
        return false;
    }
    return m->stopped_tracking && is_stopped(m, in) &&
           in->now_s - m->stopped_since_s >= m->cfg.stopped_s;
}

uint32_t immob_step(immob_t *m, const immob_inputs_t *in, bool *relay_on)
{
    uint32_t events = 0;

    /* Track how long the vehicle has been stopped, even before any request,
     * so a request for an already-parked car engages without extra delay. */
    if (!is_stopped(m, in)) {
        m->stopped_tracking = false;
    } else if (!m->stopped_tracking) {
        m->stopped_tracking = true;
        m->stopped_since_s = in->now_s;
    }

    if (m->state == IMMOB_PENDING && immob_safe_to_engage(m, in)) {
        m->state = IMMOB_ENGAGED;
        events |= IMMOB_EVT_ENGAGED;
    }
    if (relay_on != NULL) {
        *relay_on = (m->state == IMMOB_ENGAGED);
    }
    return events;
}

const char *immob_state_str(immob_state_t s)
{
    switch (s) {
    case IMMOB_RELEASED: return "off";
    case IMMOB_PENDING:  return "pending";
    case IMMOB_ENGAGED:  return "ENGAGED";
    }
    return "?";
}
