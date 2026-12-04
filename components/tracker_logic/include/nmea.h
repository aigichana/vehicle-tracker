/**
 * @file nmea.h
 * @brief NMEA 0183 parser for GPS modules (u-blox NEO-6M/M8N and similar).
 *
 * Parses RMC (position, speed, date/time, validity) and GGA (satellites,
 * HDOP, altitude) from any talker: GP (GPS), GN (multi-GNSS), GL, GA, BD.
 * Every sentence must carry a valid "*HH" checksum; a corrupted sentence is
 * rejected and leaves the fix unchanged.
 *
 * Feed UART bytes to nmea_feed(); it updates the nmea_fix_t as each
 * complete sentence arrives. No dynamic memory, no OS calls.
 */
#ifndef NMEA_H
#define NMEA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NMEA_MAX_LEN 100 /* spec says 82; some receivers send longer */

typedef struct {
    bool valid;           /**< RMC status 'A' with a usable position. */
    double lat_deg;       /**< + north, - south. */
    double lon_deg;       /**< + east, - west. */
    float speed_kmh;
    float course_deg;
    bool has_time;
    uint8_t hour, minute, second; /**< UTC */
    bool has_date;
    uint8_t day, month;
    uint16_t year;
    uint8_t fix_quality;  /**< GGA: 0 none, 1 GPS, 2 DGPS... */
    uint8_t satellites;
    float hdop;           /**< 0 = unknown. Lower is better; > 5 is poor. */
    float altitude_m;
} nmea_fix_t;

typedef enum {
    NMEA_NONE = 0,     /**< nmea_feed(): sentence not complete yet. */
    NMEA_RMC,
    NMEA_GGA,
    NMEA_OTHER,        /**< Valid sentence of a type we don't use (GSV, VTG...). */
    NMEA_BAD_CHECKSUM,
    NMEA_BAD_FORMAT,
} nmea_type_t;

typedef struct {
    char buf[NMEA_MAX_LEN + 1];
    size_t len;
    bool active;
} nmea_reader_t;

/** True if the sentence ("$...*HH") has a correct XOR checksum. */
bool nmea_checksum_ok(const char *sentence);

/** Parse one sentence ("$...*HH", optional trailing CR/LF) into @p fix. */
nmea_type_t nmea_parse(const char *sentence, nmea_fix_t *fix);

/** Feed one received byte. Returns NMEA_NONE until a sentence ends. */
nmea_type_t nmea_feed(nmea_reader_t *r, char c, nmea_fix_t *fix);

#ifdef __cplusplus
}
#endif

#endif /* NMEA_H */
