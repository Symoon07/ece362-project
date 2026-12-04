#include <stdio.h>
#include "pico/stdlib.h"
#include "lcd.h"
#include "camera.h"
//#include "sdcard.h"

uint32_t photo_count = 0;
uint32_t current_photo = 0;
bool gallery_mode = false;

void init_keypad(){
    gpio_init(4);
    gpio_set_function(4, GPIO_FUNC_SIO);
    gpio_set_dir(4, GPIO_OUT);
    gpio_init(5);
    gpio_set_function(5, GPIO_FUNC_SIO);
    gpio_set_dir(5, GPIO_OUT);
    gpio_init(6);
    gpio_set_function(6, GPIO_FUNC_SIO);
    gpio_set_dir(6, GPIO_IN);
    gpio_init(7);
    gpio_set_function(7, GPIO_FUNC_SIO);
    gpio_set_dir(7, GPIO_IN);
    gpio_init(8);
    gpio_set_function(8, GPIO_FUNC_SIO);
    gpio_set_dir(8, GPIO_IN);
    gpio_init(9);
    gpio_set_function(9, GPIO_FUNC_SIO);
    gpio_set_dir(9, GPIO_IN);
}

void keypad_irq(){
    
}