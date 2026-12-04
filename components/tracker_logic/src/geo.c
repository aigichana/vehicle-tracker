/**
 * @file geo.c
 * @brief Distances, geofence and map links. See geo.h.
 */
#include "geo.h"

#include <math.h>
#include <stdio.h>

#define EARTH_RADIUS_M 6371000.0
#define DEG_TO_RAD     (3.14159265358979323846 / 180.0)

double geo_distance_m(double lat1, double lon1, double lat2, double lon2)
{
    const double p1 = lat1 * DEG_TO_RAD;
    const double p2 = lat2 * DEG_TO_RAD;
    const double dp = (lat2 - lat1) * DEG_TO_RAD;
    const double dl = (lon2 - lon1) * DEG_TO_RAD;
    const double s1 = sin(dp / 2.0);
    const double s2 = sin(dl / 2.0);
    const double a = s1 * s1 + cos(p1) * cos(p2) * s2 * s2;
    return 2.0 * EARTH_RADIUS_M * atan2(sqrt(a), sqrt(1.0 - a));
}

void geofence_set(geofence_t *g, double lat, double lon, float radius_m, float hyst_m)
{
    *g = (geofence_t){
        .enabled = true,
        .lat = lat,
        .lon = lon,
        .radius_m = radius_m,
        .hyst_m = hyst_m,
    };
}

void geofence_disable(geofence_t *g)
{
    g->enabled = false;
    g->known = false;
}

geofence_event_t geofence_update(geofence_t *g, double lat, double lon)
{
    if (!g->enabled) {
        return GEOFENCE_NONE;
    }
    const double d = geo_distance_m(g->lat, g->lon, lat, lon);
    const double exit_m = (double)g->radius_m + (double)g->hyst_m;

    if (!g->known) {
        g->known = true;
        g->inside = d <= exit_m;
        return g->inside ? GEOFENCE_NONE : GEOFENCE_EXITED;
    }
    if (g->inside && d > exit_m) {
        g->inside = false;
        return GEOFENCE_EXITED;
    }
    if (!g->inside && d <= (double)g->radius_m) {
        g->inside = true;
        return GEOFENCE_ENTERED;
    }
    return GEOFENCE_NONE;
}

size_t geo_format_coord(double deg, char *buf, size_t len)
{
    const long micro = (long)(deg * 1e6 + (deg >= 0.0 ? 0.5 : -0.5));
    const unsigned long mag = (unsigned long)(micro < 0 ? -micro : micro);
    const int n = snprintf(buf, len, "%s%lu.%06lu", micro < 0 ? "-" : "", mag / 1000000ul, mag % 1000000ul);
    if (n < 0 || len == 0) {
        return 0;
    }
    return (size_t)n < len ? (size_t)n : len - 1;
}

size_t geo_format_link(double lat, double lon, char *buf, size_t len)
{
    char a[16];
    char b[16];
    geo_format_coord(lat, a, sizeof(a));
    geo_format_coord(lon, b, sizeof(b));
    const int n = snprintf(buf, len, "https://maps.google.com/?q=%s,%s", a, b);
    if (n < 0 || len == 0) {
        return 0;
    }
    return (size_t)n < len ? (size_t)n : len - 1;
}
