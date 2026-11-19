#include "gps.h"
#include "minmea.h"
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/dma.h"
#include "hardware/uart.h"

#define GPS_UART uart1
#define GPS_RX_PIN 27
#define GPS_TX_PIN 26
#define GPS_BAUD 9600

#define GPS_BUFFER_BITS 12
#define GPS_BUFFER_SIZE (1u << GPS_BUFFER_BITS)
#define GPS_SENTENCE_SIZE 83

static volatile uint8_t __attribute__((aligned(GPS_BUFFER_SIZE))) rx_buffer[GPS_BUFFER_SIZE];
static int gps_dma_channel = -1;
static uint read_index = 0;
static char sentence[GPS_SENTENCE_SIZE];
static uint sentence_length;
static gps_fix_t current_fix = {.fix_age_ms = UINT32_MAX};
static uint64_t last_update_us;
static bool have_sentence;

static void gps_init_uart(void);
static void gps_init_dma(void);
static bool gps_configure(void);

bool gps_init(void) {
    gps_init_uart();
    gps_init_dma();

    return gps_configure();
}

static void gps_init_uart(void) {
    uart_init(GPS_UART, GPS_BAUD);
    uart_set_format(GPS_UART, 8, 1, UART_PARITY_NONE);
    uart_set_hw_flow(GPS_UART, false, false);
    uart_set_fifo_enabled(GPS_UART, true);
    uart_set_irqs_enabled(GPS_UART, false, false);

    /* GP26/27 use function 11 for UART1 TX/RX. */
    gpio_set_function(GPS_TX_PIN, GPIO_FUNC_UART_AUX);
    gpio_set_function(GPS_RX_PIN, GPIO_FUNC_UART_AUX);

    /* Keep receiving after a break or framing error during GPS power-up. */
    hw_write_masked(&uart_get_hw(GPS_UART)->dmacr, UART_UARTDMACR_RXDMAE_BITS,
                    UART_UARTDMACR_RXDMAE_BITS | UART_UARTDMACR_DMAONERR_BITS);
}

static void gps_init_dma(void) {
    gps_dma_channel = dma_claim_unused_channel(true);
    dma_channel_config_t cfg = dma_channel_get_default_config(gps_dma_channel);
    channel_config_set_transfer_data_size(&cfg, DMA_SIZE_8);
    channel_config_set_read_increment(&cfg, false);
    channel_config_set_write_increment(&cfg, true);
    channel_config_set_ring(&cfg, true, GPS_BUFFER_BITS);
    channel_config_set_dreq(&cfg, uart_get_dreq(GPS_UART, false));

    dma_channel_configure(gps_dma_channel, &cfg, rx_buffer, &uart_get_hw(GPS_UART)->dr,
                         dma_encode_transfer_count_with_self_trigger(GPS_BUFFER_SIZE), true);
}

/* AI assisted */
static bool gps_wait_ack(uint8_t command) {
    uint8_t reply[10] = {0};
    uint64_t deadline = time_us_64() + 1000000;

    while (time_us_64() < deadline) {
        int byte = gps_read_byte();
        if (byte == GPS_RX_EMPTY) {
            tight_loop_contents();
            continue;
        }

        memmove(reply, reply + 1, sizeof(reply) - 1);
        reply[9] = (uint8_t)byte;
        if (reply[0] != 0xB5 || reply[1] != 0x62 || reply[2] != 0x05 ||
            reply[3] > 1 || reply[4] != 2 || reply[5] != 0 ||
            reply[6] != 0x06 || reply[7] != command) {
            continue;
        }

        uint8_t ck_a = 0, ck_b = 0;
        for (uint i = 2; i < 8; i++) {
            ck_a += reply[i];
            ck_b += ck_a;
        }
        if (reply[8] == ck_a && reply[9] == ck_b) {
            return reply[3] == 1; /* ACK = 1, NAK = 0. */
        }
    }

    return false;
}

static bool gps_send_config(const uint8_t *packet, uint length) {
    while (gps_read_byte() != GPS_RX_EMPTY);
    uart_write_blocking(GPS_UART, packet, length);
    if (gps_wait_ack(packet[3])) {
        return true;
    }

    return false;
}

static bool gps_configure(void) {
    /* CFG-PRT: receiver UART1, 9600 baud, 8N1. */
    static const uint8_t port[] = {
        0xB5, 0x62, 0x06, 0x00, 0x14, 0x00, /* Header, command, payload length */
        0x01, 0x00, 0x00, 0x00,             /* UART1 */
        0xD0, 0x08, 0x00, 0x00,             /* 8N1 */
        0x80, 0x25, 0x00, 0x00,             /* 9600 baud */
        0x03, 0x00, 0x03, 0x00,             /* Input/output protocol masks */
        0x00, 0x00, 0x00, 0x00,             /* Reserved */
        0x9E, 0x95                          /* Checksum */
    };
    if (!gps_send_config(port, sizeof(port))) {
        return false;
    }

    /* CFG-RATE: 1000 ms, one measurement per fix, UTC alignment. */
    static const uint8_t rate[] = {
        0xB5, 0x62, 0x06, 0x08, 0x06, 0x00,
        0xE8, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00, 0x37
    };
    if (!gps_send_config(rate, sizeof(rate))) {
        return false;
    }

    /* CFG-MSG: disable other standard NMEA sentences. */
    static const uint8_t disabled[][11] = {
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x00, 0x00, 0xFA, 0x0F}, /* GGA */
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x01, 0x00, 0xFB, 0x11}, /* GLL */
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x02, 0x00, 0xFC, 0x13}, /* GSA */
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x03, 0x00, 0xFD, 0x15}, /* GSV */
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x05, 0x00, 0xFF, 0x19}, /* VTG */
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x06, 0x00, 0x00, 0x1B}, /* GRS */
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x07, 0x00, 0x01, 0x1D}, /* GST */
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x08, 0x00, 0x02, 0x1F}, /* ZDA */
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x09, 0x00, 0x03, 0x21}, /* GBS */
        {0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x0A, 0x00, 0x04, 0x23}, /* DTM */
    };
    for (uint i = 0; i < sizeof(disabled) / sizeof(disabled[0]); i++) {
        if (!gps_send_config(disabled[i], sizeof(disabled[i]))) {
            return false;
        }
    }

    /* CFG-INF: turn off NMEA TXT diagnostics. */
    static const uint8_t info[] = {
        0xB5, 0x62, 0x06, 0x02, 0x0A, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x13, 0xF0
    };
    if (!gps_send_config(info, sizeof(info))) {
        return false;
    }

    /* CFG-MSG: RMC (class 0xF0, ID 0x04), once per fix = 1 Hz. */
    static const uint8_t rmc[] = {
        0xB5, 0x62, 0x06, 0x01, 0x03, 0x00, 0xF0, 0x04, 0x01, 0xFF, 0x18
    };

    return gps_send_config(rmc, sizeof(rmc));
}

int gps_read_byte(void) {
    if (gps_dma_channel < 0) {
        return GPS_RX_EMPTY;
    }

    uint remaining = dma_hw->ch[gps_dma_channel].transfer_count & DMA_CH0_TRANS_COUNT_COUNT_BITS;
    uint write_index = (GPS_BUFFER_SIZE - remaining) % GPS_BUFFER_SIZE;
    if (read_index == write_index) {
        return GPS_RX_EMPTY;
    }

    int byte = rx_buffer[read_index];
    read_index = (read_index + 1) % GPS_BUFFER_SIZE;

    return byte;
}

static bool gps_coordinate(const struct minmea_float *raw, int limit, int32_t *out) {
    if (raw->scale <= 0) return false;

    int64_t value = raw->value;
    if (value < 0) value = -value;
    int64_t scale = raw->scale;
    int64_t degrees = value / (100 * scale);
    int64_t minutes = value % (100 * scale);
    if (minutes >= 60 * scale || degrees > limit ||
        (degrees == limit && minutes != 0)) return false;

    /* NMEA degrees/minutes to degrees * 10^7, truncated toward zero. */
    int64_t coordinate = degrees * 10000000 + minutes * 10000000 / (60 * scale);
    *out = (int32_t)(raw->value < 0 ? -coordinate : coordinate);
    return true;
}

static bool gps_datetime(const struct minmea_sentence_rmc *rmc, gps_datetime_t *out) {
    const struct minmea_time *t = &rmc->time;
    const struct minmea_date *d = &rmc->date;
    if (t->hours < 0 || t->hours > 23 || t->minutes < 0 || t->minutes > 59 ||
        t->seconds < 0 || t->seconds > 60 || t->microseconds < 0 ||
        t->microseconds > 999999 || d->year < 0 || d->year > 99 ||
        d->month < 1 || d->month > 12 || d->day < 1) return false;

    /* RMC has a two-digit year; use the GPS era 1980 through 2079. */
    int year = d->year >= 80 ? 1900 + d->year : 2000 + d->year;
    static const uint8_t days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int max_day = days[d->month - 1];
    if (d->month == 2 && year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)) max_day++;
    if (d->day > max_day) return false;

    *out = (gps_datetime_t){
        .year = year, .month = d->month, .day = d->day,
        .hour = t->hours, .minute = t->minutes, .second = t->seconds,
        .millisecond = t->microseconds / 1000
    };
    return true;
}

static void gps_parse_sentence(void) {
    struct minmea_sentence_rmc rmc;
    if (minmea_sentence_id(sentence, true) != MINMEA_SENTENCE_RMC ||
        !minmea_parse_rmc(&rmc, sentence)) return;

    /* Minmea permits empty direction fields; don't turn them into zero degrees. */
    union minmea_type type;
    char status, ns, ew;
    if (!minmea_scan(sentence, "t_c_c_c", &type, &status, &ns, &ew) ||
        (status != 'A' && status != 'V')) return;

    gps_fix_t next = {0};
    next.utc_valid = gps_datetime(&rmc, &next.fix_utc);
    next.position_valid = rmc.valid && (ns == 'N' || ns == 'S') &&
        (ew == 'E' || ew == 'W') &&
        gps_coordinate(&rmc.latitude, 90, &next.latitude_e7) &&
        gps_coordinate(&rmc.longitude, 180, &next.longitude_e7);
    if (!next.position_valid) {
        next.latitude_e7 = 0;
        next.longitude_e7 = 0;
    }
    current_fix = next;
    last_update_us = time_us_64();
    have_sentence = true;
}

void gps_process(void) {
    int byte;
    while ((byte = gps_read_byte()) != GPS_RX_EMPTY) {
        if (byte == '$') sentence_length = 0;
        else if (sentence_length == 0) continue;

        /* Drop oversized or non-text input, then wait for the next '$'. */
        if (sentence_length >= sizeof(sentence) - 1 ||
            ((byte < ' ' || byte > '~') && byte != '\r' && byte != '\n')) {
            sentence_length = 0;
            continue;
        }
        sentence[sentence_length++] = (char)byte;
        if (byte == '\n') {
            sentence[sentence_length] = '\0';
            gps_parse_sentence();
            sentence_length = 0;
        }
    }
}

void gps_copy(gps_fix_t *fix) {
    if (fix == NULL) return;
    *fix = current_fix;
    uint64_t age_ms = have_sentence ? (time_us_64() - last_update_us) / 1000 : UINT32_MAX;
    fix->fix_age_ms = age_ms > UINT32_MAX ? UINT32_MAX : (uint32_t)age_ms;
}
