#ifndef GPS_H
#define GPS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t year;
    uint8_t month;          /* 1–12 */
    uint8_t day;            /* 1–31 */
    uint8_t hour;           /* 0–23 */
    uint8_t minute;         /* 0–59 */
    uint8_t second;         /* 0–60 */
    uint16_t millisecond;   /* 0–999 */
} gps_datetime_t;

typedef struct {
    int32_t latitude_e7;
    int32_t longitude_e7;
    gps_datetime_t fix_utc;

    /* Time since the latest accepted RMC was parsed; UINT32_MAX if none yet.
       This does not include time spent waiting in the DMA buffer. */
    uint32_t fix_age_ms;
    bool position_valid;
    bool utc_valid;
} gps_fix_t;

enum {
    GPS_RX_EMPTY = -1,
};

bool gps_init(void);
int gps_read_byte(void);
/* Nonblocking: drain available bytes, preserving an unfinished sentence. */
void gps_process(void);
/* Call on the same core as gps_process(); copy the latest fix and its age. */
void gps_copy(gps_fix_t *fix);

#endif
