/**
 * @file trk_commands.h
 * @brief SMS commands and alert texts for the vehicle tracker.
 *
 * Commands (send HELP for the list):
 *   LOC                   map link, speed, time
 *   STATUS                ignition, power, GPS, immobilizer, guard, fence
 *   TRACK <seconds>|OFF   periodic location reports (min 60 s)
 *   FENCE <metres>|OFF    geofence around the current position
 *   GUARD ON|OFF          parked mode: alert on ignition or towing
 *   SPEED <km/h>|OFF      overspeed alert
 *   IMMOB <pin>           immobilize (engages only when safe)
 *   RESUME <pin>          release the immobilizer
 */
#ifndef TRK_COMMANDS_H
#define TRK_COMMANDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "sms_cmd.h"
#include "tracker.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Pass a pointer to this as sms_cmd_ctx_t.user. */
typedef struct {
    trk_t *trk;
    bool state_dirty; /**< Settings or immobilizer changed: save to flash, then clear. */
} trk_cmd_ctx_t;

extern const sms_cmd_def_t trk_cmd_table[];
extern const size_t trk_cmd_count;

/** SMS text for ONE event bit (TRK_EVT_*). Returns 0 for unknown bits. */
size_t trk_format_alert(const trk_t *t, uint32_t event, char *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* TRK_COMMANDS_H */
