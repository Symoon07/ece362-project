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
    float latitude;
    float longitude;
    gps_datetime_t utc;
    uint32_t age_ms;
    bool position_valid;
    bool utc_valid;
} gps_fix_t;

enum {
    GPS_RX_EMPTY = -1,
};

bool gps_init(void);
int gps_read_byte(void);
void gps_process(void);
void gps_copy(gps_fix_t *fix);

#endif
