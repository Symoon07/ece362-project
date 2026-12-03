#include <stdio.h>
#include "pico/stdlib.h"
#include "gps.h"
#include "camera.h"
#include "lcd.h"
#include "photo.h"
#include "hardware/dma.h"

#define GPS_INTERVAL_US 10000

extern int DMA_CH_LCD;

int main(void) {
    stdio_init_all();

    gps_init();

    init_camera_system();

    init_spi_lcd();
    init_dma_lcd();
    LCD_Setup();

    lcddev.select(1);
    LCD_SetWindow(0, 0, 239, 319);
    LCD_WriteData16_Prepare();

    dma_channel_start(DMA_CH_LCD);
    dma_channel_wait_for_finish_blocking(DMA_CH_LCD);

    LCD_WriteData16_End();
    lcddev.select(0);

    uint64_t next_gps_process = time_us_64();

    while (true) {
        uint64_t now = time_us_64();
        if (now >= next_gps_process) {
            gps_process();
            next_gps_process = now + GPS_INTERVAL_US;
        }
        tight_loop_contents();
    }
}

