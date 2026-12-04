#include <stdio.h>
#include "pico/stdlib.h"
#include "lcd.h"
#include "camera.h"

int main(void) {
    stdio_init_all();
    sleep_ms(2000);

    init_spi_lcd();
    init_dma_lcd();
    LCD_Setup();

    printf("Initializing camera...\n");

    if (!init_camera_system()) {
        printf("Camera initialization failed\n");
        return 1;
    }

    printf("Camera initialized\n");


    for (;;) {
        uint64_t t1 = time_us_64();
        const uint8_t *image = read_camera_frame();
        uint64_t t2 = time_us_64();
        if (image == NULL) {
            printf("Camera capture failed\n");
            continue;
        }

        printf("Image captured\n");

        display_image(image);

        uint64_t t3 = time_us_64();

        printf("Camera: %.2f ms | LCD: %.2f ms | FPS: %.2f\n",
            (t2 - t1) / 1000.0,
            (t3 - t2) / 1000.0,
            1000000.0 / (t3 - t1));
    }
}

