#include <stdio.h>
#include "pico/stdlib.h"
#include "lcd.h"
#include "camera.h"
#include "controller.h"
int main(void){
    stdio_init_all();
    sleep_ms(2000);
    printf("Initializing LCD\n");
    init_spi_lcd();
    LCD_Setup();
    LCD_Clear(0x0000);
    init_dma_lcd();
    printf("Initializing camera\n");
    if(!init_camera_system()){
        printf("CAMERA INITIALIZATION FAILED\n");
        return 1;
    }
    printf("CAMERA INITIALIZATION PASSED\n");
    printf("Initializing controller\n");
    if(!init_controller()){
        printf("CONTROLLER INITIALIZATION FAILED\n");
        return 1;
    }
    printf("CONTROLLER INITIALIZATION PASSED\n");
    printf("SYSTEM READY\n");
    while(1){
        update_controller();
    }
}