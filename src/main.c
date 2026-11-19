#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/uart.h"
#include "gps.h"

int main() {
    stdio_init_all();

    printf("GPS raw UART diagnostic: UART1, TX=GP26, RX=GP27, 9600 8N1\n");
    if (!gps_init()) {
        printf("GPS configuration failed; continuing to listen for raw bytes.\n");
    } else {
        printf("GPS configuration acknowledged.\n");
    }
    printf("Printable bytes appear as text; other bytes appear as <HH>.\n");
    printf("Counts start after configuration. UART errors stay latched until reset.\n");

    uint32_t received = 0;
    uint32_t total_received = 0;
    uint64_t next_print = time_us_64() + 1000000;

    while (true) {
        /* This consumes the DMA buffer, so do not also call gps_process(). */
        int byte;
        while ((byte = gps_read_byte()) != GPS_RX_EMPTY) {
            received++;
            total_received++;
            if ((byte >= 0x20 && byte <= 0x7e) || byte == '\r' || byte == '\n') {
                putchar_raw(byte);
            } else {
                printf("<%02X>", (unsigned)byte);
            }
        }

        uint64_t now = time_us_64();
        if (now >= next_print) {
            next_print = now + 1000000;

            /* Read status only; DMA owns the UART data register. */
            uint32_t status = uart_get_hw(uart1)->ris;
            printf("\n[GPS] bytes=%lu total=%lu RX27=%u framing=%u break=%u overrun=%u\n",
                   (unsigned long)received, (unsigned long)total_received,
                   (unsigned)gpio_get(27),
                   (unsigned)((status & UART_UARTRIS_FERIS_BITS) != 0),
                   (unsigned)((status & UART_UARTRIS_BERIS_BITS) != 0),
                   (unsigned)((status & UART_UARTRIS_OERIS_BITS) != 0));
            received = 0;
        }

        tight_loop_contents();
    }
}
