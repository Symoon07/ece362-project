#include <stdio.h>
#include "pico/stdlib.h"
#include "lcd.h"
#include "camera.h"
#include "hardware/irq.h"
#include "controller.h"
//#include "sdcard.h"

uint32_t photo_count = 0;
uint32_t current_photo = 0;
volatile bool gallery_mode = false;
volatile bool take_photo = false;
volatile bool return_live = false;
const uint8_t *image;
const uint8_t *mem_im;
const uint8_t *buffer;

void init_keypad(){
    gpio_init(ROW2);
    gpio_set_function(ROW2, GPIO_FUNC_SIO);
    gpio_set_dir(ROW2, GPIO_OUT);
    gpio_put(ROW2, 1);
    gpio_init(ROW1);
    gpio_set_function(ROW1, GPIO_FUNC_SIO);
    gpio_set_dir(ROW1, GPIO_OUT);
    gpio_put(ROW1, 1);
    gpio_init(COL4);
    gpio_set_function(COL4, GPIO_FUNC_SIO);
    gpio_set_dir(COL4, GPIO_IN);
    gpio_pull_down(COL4);
    gpio_init(COL3);
    gpio_set_function(COL3, GPIO_FUNC_SIO);
    gpio_set_dir(COL3, GPIO_IN);
    gpio_pull_down(COL3);
    gpio_init(COL2);
    gpio_set_function(COL2, GPIO_FUNC_SIO);
    gpio_set_dir(COL2, GPIO_IN);
    gpio_pull_down(COL2);
    gpio_init(COL1);
    gpio_set_function(COL1, GPIO_FUNC_SIO);
    gpio_set_dir(COL1, GPIO_IN);
    gpio_pull_down(COL1);
    gpio_set_irq_callback(&keypad_irq);
    gpio_set_irq_enabled(COL4, GPIO_IRQ_EDGE_RISE, true);
    gpio_set_irq_enabled(COL3, GPIO_IRQ_EDGE_RISE, true);
    gpio_set_irq_enabled(COL2, GPIO_IRQ_EDGE_RISE, true);
    gpio_set_irq_enabled(COL1, GPIO_IRQ_EDGE_RISE, true);
    irq_set_enabled(IO_IRQ_BANK0, true);
}

void keypad_irq(uint gpio, uint32_t events){
    if(gpio == COL1){
        gallery_mode = false;
        gpio_set_irq_enabled(COL1, GPIO_IRQ_EDGE_RISE, false);
        gpio_set_dir(ROW2, GPIO_IN);
        sleep_us(5);
        if(gpio_get(COL1)){
            //take photo
            take_photo = true;
        }
        else{
            //return to live feed
            return_live = true;
        }
        gpio_set_dir(ROW2, GPIO_OUT);
        gpio_put(ROW2, 1);
        sleep_us(5);
        gpio_acknowledge_irq(COL1, GPIO_IRQ_EDGE_RISE);
        gpio_set_irq_enabled(COL1, GPIO_IRQ_EDGE_RISE, true);
    }
    if(gpio == COL2){
        //enter the gallery
        gallery_mode = true;
        current_photo = photo_count;
        gpio_acknowledge_irq(COL2, GPIO_IRQ_EDGE_RISE);
        buffer = mem_im; // make mem_im the current photo
    }
    if(gpio == COL3){
        //previos image
        gpio_acknowledge_irq(COL3, GPIO_IRQ_EDGE_RISE);
        if(photo_count == 0 || !gallery_mode){
           return;
        }
        if(current_photo == 1){
            current_photo = photo_count;
        }
        else {
            current_photo--;
        }
    }
    if(gpio == COL4){
        //next image
        gpio_acknowledge_irq(COL4, GPIO_IRQ_EDGE_RISE);
        if(photo_count == 0 || !gallery_mode){
            return;
        }
        if(current_photo == photo_count){
            current_photo = 1;
        }
        else {
            current_photo++;
        }
    }
}

// photo_count++;
// buffer = image;