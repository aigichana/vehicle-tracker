/**
 * @file nmea.c
 * @brief NMEA 0183 RMC/GGA parser. See nmea.h.
 */
#include "nmea.h"

#include <stdlib.h>
#include <string.h>

#define MAX_FIELDS     24
#define KNOTS_TO_KMH   1.852

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

bool nmea_checksum_ok(const char *s)
{
    uint8_t sum = 0;
    const char *p;

    if (s == NULL || s[0] != '$') {
        return false;
    }
    for (p = s + 1; *p != '\0' && *p != '*'; p++) {
        sum ^= (uint8_t)*p;
    }
    if (*p != '*') {
        return false;
    }
    const int hi = hex_value(p[1]);
    const int lo = hex_value(p[1] != '\0' ? p[2] : '\0');
    return hi >= 0 && lo >= 0 && sum == (uint8_t)(hi * 16 + lo);
}

/* Split on commas in place. Empty fields are kept (they matter in NMEA). */
static int split_fields(char *buf, char *fields[], int max)
{
    int n = 0;
    fields[n++] = buf;
    for (char *p = buf; *p != '\0'; p++) {
        if (*p == ',') {
            *p = '\0';
            if (n < max) {
                fields[n++] = p + 1;
            }
        }
    }
    return n;
}

static bool parse_double(const char *s, double *out)
{
    char *end = NULL;
    if (s == NULL || *s == '\0') {
        return false;
    }
    const double v = strtod(s, &end);
    if (*end != '\0') {
        return false;
    }
    *out = v;
    return true;
}

static bool two_digits(const char *s, unsigned *out)
{
    if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9') {
        return false;
    }
    *out = (unsigned)(s[0] - '0') * 10u + (unsigned)(s[1] - '0');
    return true;
}

/* "hhmmss" or "hhmmss.ss" */
static void parse_time(const char *s, nmea_fix_t *fix)
{
    unsigned h, m, sec;
    if (strlen(s) >= 6 && two_digits(s, &h) && two_digits(s + 2, &m) && two_digits(s + 4, &sec) &&
        h < 24 && m < 60 && sec < 61) {
        fix->hour = (uint8_t)h;
        fix->minute = (uint8_t)m;
        fix->second = (uint8_t)sec;
        fix->has_time = true;
    }
}

/* "ddmmyy" */
static void parse_date(const char *s, nmea_fix_t *fix)
{
    unsigned d, mo, y;
    if (strlen(s) == 6 && two_digits(s, &d) && two_digits(s + 2, &mo) && two_digits(s + 4, &y) &&
        d >= 1 && d <= 31 && mo >= 1 && mo <= 12) {
        fix->day = (uint8_t)d;
        fix->month = (uint8_t)mo;
        fix->year = (uint16_t)(y < 80u ? 2000u + y : 1900u + y);
        fix->has_date = true;
    }
}

/* "ddmm.mmmm" (lat) or "dddmm.mmmm" (lon) + hemisphere -> signed degrees. */
static bool parse_coord(const char *value, const char *hemi, bool is_lat, double *out)
{
    double v;
    if (!parse_double(value, &v) || v < 0.0) {
        return false;
    }
    const double deg = (double)(long)(v / 100.0);
    const double min = v - deg * 100.0;
    double result = deg + min / 60.0;

    if (min >= 60.0 || result > (is_lat ? 90.0 : 180.0)) {
        return false;
    }
    if (hemi[0] == (is_lat ? 'S' : 'W')) {
        result = -result;
    } else if (hemi[0] != (is_lat ? 'N' : 'E')) {
        return false;
    }
    *out = result;
    return true;
}

/* $xxRMC,time,status,lat,N/S,lon,E/W,knots,course,date,magvar,E/W[,mode]*hh */
static nmea_type_t parse_rmc(char *f[], int n, nmea_fix_t *fix)
{
    double lat, lon, num;

    if (n < 10) {
        return NMEA_BAD_FORMAT;
    }
    parse_time(f[1], fix);
    parse_date(f[9], fix);

    bool valid = (f[2][0] == 'A');
    if (n >= 13 && f[12][0] == 'N') { /* NMEA 2.3 mode: N = data not valid */
        valid = false;
    }
    if (valid && parse_coord(f[3], f[4], true, &lat) && parse_coord(f[5], f[6], false, &lon)) {
        fix->lat_deg = lat;
        fix->lon_deg = lon;
        fix->speed_kmh = parse_double(f[7], &num) ? (float)(num * KNOTS_TO_KMH) : 0.0f;
        fix->course_deg = parse_double(f[8], &num) ? (float)num : 0.0f;
    } else {
        valid = false; /* keep the old position, but mark it invalid */
    }
    fix->valid = valid;
    return NMEA_RMC;
}

/* $xxGGA,time,lat,N/S,lon,E/W,quality,sats,hdop,alt,M,geoid,M,age,station*hh */
static nmea_type_t parse_gga(char *f[], int n, nmea_fix_t *fix)
{
    double num;

    if (n < 10) {
        return NMEA_BAD_FORMAT;
    }
    fix->fix_quality = (parse_double(f[6], &num) && num >= 0.0 && num < 10.0) ? (uint8_t)num : 0;
    fix->satellites = (parse_double(f[7], &num) && num >= 0.0 && num < 100.0) ? (uint8_t)num : 0;
    fix->hdop = parse_double(f[8], &num) ? (float)num : 0.0f;
    fix->altitude_m = parse_double(f[9], &num) ? (float)num : 0.0f;
    return NMEA_GGA;
}

nmea_type_t nmea_parse(const char *sentence, nmea_fix_t *fix)
{
    char buf[NMEA_MAX_LEN + 1];
    char *fields[MAX_FIELDS];

    if (sentence == NULL || fix == NULL || sentence[0] != '$') {
        return NMEA_BAD_FORMAT;
    }
    if (!nmea_checksum_ok(sentence)) {
        return NMEA_BAD_CHECKSUM;
    }
    const char *star = strchr(sentence, '*');
    const size_t len = (size_t)(star - sentence) - 1; /* between '$' and '*' */
    if (len >= sizeof(buf)) {
        return NMEA_BAD_FORMAT;
    }
    memcpy(buf, sentence + 1, len);
    buf[len] = '\0';

    const int n = split_fields(buf, fields, MAX_FIELDS);
    const char *id = fields[0];
    if (strlen(id) != 5) {
        return NMEA_OTHER;
    }
    if (strcmp(id + 2, "RMC") == 0) {
        return parse_rmc(fields, n, fix);
    }
    if (strcmp(id + 2, "GGA") == 0) {
        return parse_gga(fields, n, fix);
    }
    return NMEA_OTHER;
}

nmea_type_t nmea_feed(nmea_reader_t *r, char c, nmea_fix_t *fix)
{
    if (c == '$') { /* start of sentence: drop anything half-received */
        r->len = 0;
        r->active = true;
        r->buf[r->len++] = c;
        return NMEA_NONE;
    }
    if (!r->active) {
        return NMEA_NONE;
    }
    if (c == '\r' || c == '\n') {
        r->active = false;
        r->buf[r->len] = '\0';
        return nmea_parse(r->buf, fix);
    }
    if (r->len >= NMEA_MAX_LEN) {
        r->active = false;
        return NMEA_BAD_FORMAT;
    }
    r->buf[r->len++] = c;
    return NMEA_NONE;
}
