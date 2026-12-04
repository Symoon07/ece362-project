#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "lcd.h"
#include "camera.h"
#include "controller.h"
#include "ff.h"
#define IMAGE_SIZE 153600
#define MAX_PHOTOS 9999
#define DEBOUNCE_US 200000
uint32_t photo_count = 0;
uint32_t current_photo = 0;
bool gallery_mode = false;
bool live_feed = true;
static volatile char pending_key = 0;
static uint64_t last_press = 0;
static const uint8_t *image = NULL;
static FATFS fs;
static FIL file;
static bool sd_ready = false;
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
    if(!(events & GPIO_IRQ_EDGE_RISE)){
        return;
    }
    if(gpio != COL1 && gpio != COL2 && gpio != COL3 && gpio != COL4){
        return;
    }
    uint64_t now = time_us_64();
    if(last_press != 0 && now - last_press < DEBOUNCE_US){
        return;
    }
    char key = 0;
    gpio_set_irq_enabled(COL1, GPIO_IRQ_EDGE_RISE, false);
    gpio_set_irq_enabled(COL2, GPIO_IRQ_EDGE_RISE, false);
    gpio_set_irq_enabled(COL3, GPIO_IRQ_EDGE_RISE, false);
    gpio_set_irq_enabled(COL4, GPIO_IRQ_EDGE_RISE, false);
    gpio_set_dir(ROW2, GPIO_IN);
    busy_wait_us_32(5);
    if(gpio_get(gpio)){
        if(gpio == COL1){
            key = '1';
        }
        if(gpio == COL2){
            key = '2';
        }
        if(gpio == COL3){
            key = '3';
        }
        if(gpio == COL4){
            key = 'A';
        }
    }
    else if(gpio == COL1){
        gpio_set_dir(ROW1, GPIO_IN);
        gpio_set_dir(ROW2, GPIO_OUT);
        gpio_put(ROW2, 1);
        busy_wait_us_32(5);
        if(gpio_get(COL1)){
            key = '4';
        }
    }
    gpio_set_dir(ROW1, GPIO_OUT);
    gpio_put(ROW1, 1);
    gpio_set_dir(ROW2, GPIO_OUT);
    gpio_put(ROW2, 1);
    busy_wait_us_32(5);
    gpio_acknowledge_irq(COL1, GPIO_IRQ_EDGE_RISE);
    gpio_acknowledge_irq(COL2, GPIO_IRQ_EDGE_RISE);
    gpio_acknowledge_irq(COL3, GPIO_IRQ_EDGE_RISE);
    gpio_acknowledge_irq(COL4, GPIO_IRQ_EDGE_RISE);
    gpio_set_irq_enabled(COL1, GPIO_IRQ_EDGE_RISE, true);
    gpio_set_irq_enabled(COL2, GPIO_IRQ_EDGE_RISE, true);
    gpio_set_irq_enabled(COL3, GPIO_IRQ_EDGE_RISE, true);
    gpio_set_irq_enabled(COL4, GPIO_IRQ_EDGE_RISE, true);
    if(key != 0){
        pending_key = key;
        last_press = now;
    }
}
static void photo_filename(char *filename, uint32_t number){
    snprintf(filename, 20, "0:/IMG%04lu.BIN", (unsigned long)number);
}
bool init_controller(){
    FRESULT result = f_mount(&fs, "0:", 1);
    if(result != FR_OK){
        printf("SD MOUNT FAILED: %d\n", result);
        return false;
    }
    photo_count = 0;
    current_photo = 0;
    char filename[20];
    FILINFO info;
    for(uint32_t i = 1; i <= MAX_PHOTOS; i++){
        photo_filename(filename, i);
        result = f_stat(filename, &info);
        if(result == FR_NO_FILE){
            break;
        }
        if(result != FR_OK){
            printf("PHOTO SCAN FAILED: %d\n", result);
            return false;
        }
        if(info.fsize != IMAGE_SIZE || (info.fattrib & AM_DIR)){
            printf("INVALID PHOTO: %s\n", filename);
            return false;
        }
        photo_count = i;
    }
    current_photo = photo_count;
    sd_ready = true;
    printf("SD MOUNT PASSED\n");
    printf("Photos found: %lu\n", (unsigned long)photo_count);
    init_keypad();
    return true;
}
void update_live_feed(){
    const uint8_t *new_image = read_camera_frame();
    if(new_image != NULL){
        image = new_image;
        display_image(image);
    }
}
bool capture_photo(){
    if(!sd_ready || image == NULL || photo_count >= MAX_PHOTOS){
        printf("CANNOT SAVE PHOTO\n");
        return false;
    }
    char filename[20];
    photo_filename(filename, photo_count + 1);
    uint32_t start = time_us_32();
    FRESULT result = f_open(&file, filename, FA_WRITE | FA_CREATE_NEW);
    if(result != FR_OK){
        printf("PHOTO OPEN FAILED: %d\n", result);
        return false;
    }
    UINT bytes_written = 0;
    result = f_write(&file, image, IMAGE_SIZE, &bytes_written);
    FRESULT close_result = f_close(&file);
    if(result != FR_OK || close_result != FR_OK || bytes_written != IMAGE_SIZE){
        printf("PHOTO SAVE FAILED\n");
        f_unlink(filename);
        return false;
    }
    photo_count++;
    current_photo = photo_count;
    uint32_t elapsed = time_us_32() - start;
    printf("Saved %s\n", filename);
    printf("Save time: %lu us\n", (unsigned long)elapsed);
    printf("Total photos: %lu\n", (unsigned long)photo_count);
    return true;
}
bool load_photo(){
    if(!sd_ready || current_photo == 0 || current_photo > photo_count){
        return false;
    }
    char filename[20];
    photo_filename(filename, current_photo);
    uint8_t *gallery_buffer = get_gallery_buffer();
    uint32_t start = time_us_32();
    FRESULT result = f_open(&file, filename, FA_READ);
    if(result != FR_OK){
        printf("PHOTO OPEN FAILED: %d\n", result);
        return false;
    }
    UINT bytes_read = 0;
    result = f_read(&file, gallery_buffer, IMAGE_SIZE, &bytes_read);
    FRESULT close_result = f_close(&file);
    if(result != FR_OK || close_result != FR_OK || bytes_read != IMAGE_SIZE){
        printf("PHOTO LOAD FAILED\n");
        return false;
    }
    uint32_t elapsed = time_us_32() - start;
    display_image(gallery_buffer);
    printf("Loaded %s\n", filename);
    printf("Load time: %lu us\n", (unsigned long)elapsed);
    printf("Photo %lu of %lu\n", (unsigned long)current_photo, (unsigned long)photo_count);
    return true;
}
void update_controller(){
    uint32_t irq_state = save_and_disable_interrupts();
    char key = pending_key;
    pending_key = 0;
    restore_interrupts(irq_state);
    if(key != 0){
        printf("Key: %c\n", key);
    }
    if(key == '1'){
        if(live_feed && image != NULL){
            live_feed = false;
            gallery_mode = false;
            capture_photo();
        }
    }
    else if(key == '2'){
        if(photo_count > 0){
            uint32_t previous_photo = current_photo;
            current_photo = photo_count;
            if(load_photo()){
                live_feed = false;
                gallery_mode = true;
            }
            else{
                current_photo = previous_photo;
            }
        }
        else{
            printf("NO SAVED PHOTOS\n");
        }
    }
    else if(key == '3'){
        if(gallery_mode && photo_count > 0){
            uint32_t previous_photo = current_photo;
            if(current_photo == 1){
                current_photo = photo_count;
            }
            else{
                current_photo--;
            }
            if(!load_photo()){
                current_photo = previous_photo;
            }
        }
    }
    else if(key == 'A'){
        if(gallery_mode && photo_count > 0){
            uint32_t previous_photo = current_photo;
            if(current_photo == photo_count){
                current_photo = 1;
            }
            else{
                current_photo++;
            }
            if(!load_photo()){
                current_photo = previous_photo;
            }
        }
    }
    else if(key == '4'){
        gallery_mode = false;
        live_feed = true;
        image = NULL;
        printf("Returning to live feed\n");
    }
    if(live_feed){
        update_live_feed();
    }
}