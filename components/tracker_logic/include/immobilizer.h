/**
 * @file immobilizer.h
 * @brief Immobilizer that never cuts the engine of a moving vehicle.
 *
 * An IMMOB command does not switch the relay straight away. It sets PENDING,
 * and the relay engages only when that is safe:
 *   - the ignition is OFF (engine not running), or
 *   - GPS has a valid fix showing speed <= max_speed_kmh continuously for
 *     stopped_s seconds (unless ignition_off_only is set).
 * No GPS fix while the engine runs = speed unknown = NOT safe.
 *
 * After a reboot, a saved ENGAGED/PENDING state comes back as PENDING, not
 * ENGAGED. A tracker that browns out and reboots while the car is driving
 * must re-check that the car has stopped before cutting it again.
 *
 * Wire the relay so that it blocks the starter or fuel pump when energized
 * (normally-closed contacts in series). If the tracker dies, the car still works.
 */
#ifndef IMMOBILIZER_H
#define IMMOBILIZER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IMMOB_RELEASED = 0, /**< Normal: vehicle can run. */
    IMMOB_PENDING,      /**< Requested; waiting until it is safe. */
    IMMOB_ENGAGED,      /**< Relay on: vehicle cannot start. */
} immob_state_t;

enum {
    IMMOB_EVT_ENGAGED = 1u << 0,
};

typedef struct {
    float max_speed_kmh;     /**< "Stopped" means at or below this (GPS drift). */
    uint32_t stopped_s;      /**< ...continuously for this long. */
    bool ignition_off_only;  /**< true: only ever engage with the ignition off. */
} immob_config_t;

typedef struct {
    uint32_t now_s;
    bool ignition_on;
    bool fix_valid;
    float speed_kmh;
} immob_inputs_t;

typedef struct {
    immob_config_t cfg;
    immob_state_t state;
    bool stopped_tracking;
    uint32_t stopped_since_s;
} immob_t;

void immob_config_default(immob_config_t *cfg);
void immob_init(immob_t *m, const immob_config_t *cfg);

/** Load the state saved before a reboot. ENGAGED and PENDING both come back as PENDING. */
void immob_restore(immob_t *m, immob_state_t saved);

/** Ask to immobilize. Returns false if already ENGAGED. */
bool immob_request(immob_t *m);

/** Release immediately (always safe). */
void immob_release(immob_t *m);

/** True if the relay may be switched on right now. */
bool immob_safe_to_engage(const immob_t *m, const immob_inputs_t *in);

/** Call regularly. Sets *relay_on and returns IMMOB_EVT_* flags. */
uint32_t immob_step(immob_t *m, const immob_inputs_t *in, bool *relay_on);

const char *immob_state_str(immob_state_t s);

#ifdef __cplusplus
}
#endif

#endif /* IMMOBILIZER_H */
