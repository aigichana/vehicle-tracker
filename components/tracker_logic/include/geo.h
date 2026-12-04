/**
 * @file geo.h
 * @brief Distances, circular geofence with hysteresis, and map links.
 */
#ifndef GEO_H
#define GEO_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool enabled;
    double lat, lon;  /**< Centre. */
    float radius_m;
    float hyst_m;     /**< Must go this far beyond the radius to count as "left" (GPS jitter). */
    bool known;       /**< Has a position been checked since the fence was set? */
    bool inside;
} geofence_t;

typedef enum {
    GEOFENCE_NONE = 0,
    GEOFENCE_EXITED,
    GEOFENCE_ENTERED,
} geofence_event_t;

/** Great-circle distance in metres (haversine). */
double geo_distance_m(double lat1, double lon1, double lat2, double lon2);

void geofence_set(geofence_t *g, double lat, double lon, float radius_m, float hyst_m);
void geofence_disable(geofence_t *g);

/**
 * Check a new position. Leaving needs distance > radius + hyst; coming back
 * needs distance <= radius. The first check after geofence_set() reports
 * EXITED if the position is already outside.
 */
geofence_event_t geofence_update(geofence_t *g, double lat, double lon);

/** "-1.286389" (6 decimals, about 0.1 m). Uses integer maths only. */
size_t geo_format_coord(double deg, char *buf, size_t len);

/** "https://maps.google.com/?q=-1.286389,36.817223" - opens in any phone's map app. */
size_t geo_format_link(double lat, double lon, char *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* GEO_H */
