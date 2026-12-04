
#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "lcd.h"
#include "camera.h"
#include "controller.h"
#include "ff.h"
#include "gps.h"
#define IMAGE_SIZE 153600
#define GPS_SIZE sizeof(gps_fix_t)
#define PHOTO_SIZE (IMAGE_SIZE + GPS_SIZE)
#define MAX_PHOTOS 9999
#define DEBOUNCE_US 200000
#define GPS_MAX_AGE_MS 3000
#define OVERLAY_WIDTH 320
#define OVERLAY_HEIGHT 38
#define OVERLAY_Y 202
extern lcd_dev_t lcddev;
void LCD_SetWindow(uint16_t xStart, uint16_t yStart, uint16_t xEnd, uint16_t yEnd);
void LCD_WriteData16_Prepare(void);
void LCD_WriteData16(uint16_t data);
void LCD_WriteData16_End(void);
void display_image(const uint8_t *buffer);
uint32_t photo_count = 0;
uint32_t current_photo = 0;
bool gallery_mode = false;
bool live_feed = true;
static bool blue_filter = false;
static volatile char pending_key = 0;
static uint64_t last_press = 0;
static const uint8_t *image = NULL;
static FATFS fs;
static FIL file;
static bool sd_ready = false;
static gps_fix_t gallery_fix = {.age_ms = UINT32_MAX};
static const uint8_t font[128][7] = {
    ['0'] = {14, 17, 19, 21, 25, 17, 14},
    ['1'] = {4, 12, 4, 4, 4, 4, 14},
    ['2'] = {14, 17, 1, 2, 4, 8, 31},
    ['3'] = {30, 1, 1, 14, 1, 1, 30},
    ['4'] = {2, 6, 10, 18, 31, 2, 2},
    ['5'] = {31, 16, 16, 30, 1, 1, 30},
    ['6'] = {14, 16, 16, 30, 17, 17, 14},
    ['7'] = {31, 1, 2, 4, 8, 8, 8},
    ['8'] = {14, 17, 17, 14, 17, 17, 14},
    ['9'] = {14, 17, 17, 15, 1, 1, 14},
    ['A'] = {14, 17, 17, 31, 17, 17, 17},
    ['B'] = {30, 17, 17, 30, 17, 17, 30},
    ['E'] = {31, 16, 16, 30, 16, 16, 31},
    ['G'] = {14, 17, 16, 23, 17, 17, 15},
    ['I'] = {14, 4, 4, 4, 4, 4, 14},
    ['L'] = {16, 16, 16, 16, 16, 16, 31},
    ['N'] = {17, 25, 21, 19, 17, 17, 17},
    ['O'] = {14, 17, 17, 17, 17, 17, 14},
    ['P'] = {30, 17, 17, 30, 16, 16, 16},
    ['S'] = {15, 16, 16, 14, 1, 1, 30},
    ['T'] = {31, 4, 4, 4, 4, 4, 4},
    ['U'] = {17, 17, 17, 17, 17, 17, 14},
    ['V'] = {17, 17, 17, 17, 17, 10, 4},
    [':'] = {0, 4, 4, 0, 4, 4, 0},
    ['.'] = {0, 0, 0, 0, 0, 12, 12},
    ['-'] = {0, 0, 0, 31, 0, 0, 0}
};
static void draw_gps_overlay(const gps_fix_t *fix, const uint8_t *frame){
    char latitude[32] = {0};
    char longitude[32] = {0};
    if(fix->position_valid){
        snprintf(latitude, sizeof(latitude), "LAT: %.6f", (double)fix->latitude);
        snprintf(longitude, sizeof(longitude), "LON: %.6f", (double)fix->longitude);
    }
    else{
        snprintf(latitude, sizeof(latitude), "GPS UNAVAILABLE");
    }
    lcddev.select(1);
    LCD_SetWindow(0, OVERLAY_Y, OVERLAY_WIDTH - 1, OVERLAY_Y + OVERLAY_HEIGHT - 1);
    LCD_WriteData16_Prepare();
    for(uint16_t y = 0; y < OVERLAY_HEIGHT; y++){
        const char *line = NULL;
        uint8_t font_row = 0;
        if(y >= 3 && y < 17){
            line = latitude;
            font_row = (y - 3) / 2;
        }
        else if(y >= 21 && y < 35){
            line = longitude;
            font_row = (y - 21) / 2;
        }
        for(uint16_t x = 0; x < OVERLAY_WIDTH; x++){
            uint32_t index = ((OVERLAY_Y + y) * OVERLAY_WIDTH + x) * 2;
            uint16_t color = ((uint16_t)frame[index] << 8) | frame[index + 1];
            if(line != NULL && x >= 8){
                uint16_t text_x = x - 8;
                uint16_t char_index = text_x / 12;
                uint8_t font_col = (text_x % 12) / 2;
                if(char_index < 32 && font_col < 5){
                    uint8_t character = (uint8_t)line[char_index];
                    if(character < 128){
                        if(font[character][font_row] & (1u << (4 - font_col))){
                            color = 0xFFFF;
                        }
                    }
                }
            }
            LCD_WriteData16(color);
        }
    }
    LCD_WriteData16_End();
    lcddev.select(0);
}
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
    else{
        gpio_set_dir(ROW1, GPIO_IN);
        gpio_set_dir(ROW2, GPIO_OUT);
        gpio_put(ROW2, 1);
        busy_wait_us_32(5);
        if(gpio_get(gpio)){
            if(gpio == COL1){
                key = '4';
            }
            if(gpio == COL2){
                key = '5';
            }
            if(gpio == COL3){
                key = '6';
            }
            if(gpio == COL4){
                key = 'B';
            }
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
static void print_gps(const gps_fix_t *fix){
    if(fix->position_valid){
        printf("Latitude: %.6f\n", (double)fix->latitude);
        printf("Longitude: %.6f\n", (double)fix->longitude);
    }
    else{
        printf("GPS POSITION UNAVAILABLE\n");
    }
    if(fix->utc_valid){
        printf("UTC: %04d-%02d-%02d %02d:%02d:%02d.%03d\n",
            (int)fix->utc.year,
            (int)fix->utc.month,
            (int)fix->utc.day,
            (int)fix->utc.hour,
            (int)fix->utc.minute,
            (int)fix->utc.second,
            (int)fix->utc.millisecond);
    }
    else{
        printf("GPS TIME UNAVAILABLE\n");
    }
    if(fix->age_ms != UINT32_MAX){
        printf("GPS age at capture: %lu ms\n", (unsigned long)fix->age_ms);
    }
    else{
        printf("NO GPS DATA AVAILABLE\n");
    }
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
        if((info.fsize != IMAGE_SIZE && info.fsize != PHOTO_SIZE) || (info.fattrib & AM_DIR)){
            printf("INVALID PHOTO: %s\n", filename);
            return false;
        }
        photo_count = i;
    }
    current_photo = photo_count;
    sd_ready = true;
    printf("SD MOUNT PASSED\n");
    printf("Photos found: %lu\n", (unsigned long)photo_count);
    printf("GPS metadata size: %lu bytes\n", (unsigned long)GPS_SIZE);
    printf("New photo size: %lu bytes\n", (unsigned long)PHOTO_SIZE);
    init_keypad();
    return true;
}
static void apply_blue_filter(uint8_t *frame){
    for(uint32_t i = 0; i < IMAGE_SIZE; i += 2){
        uint16_t pixel = ((uint16_t)frame[i] << 8) | frame[i + 1];
        uint16_t red = (pixel >> 11) & 0x1F;
        uint16_t green = (pixel >> 5) & 0x3F;
        uint16_t blue = pixel & 0x1F;
        red = red >> 1;
        green = (green * 3) >> 2;
        blue = blue + 8;
        if(blue > 31){
            blue = 31;
        }
        pixel = (red << 11) | (green << 5) | blue;
        frame[i] = pixel >> 8;
        frame[i + 1] = pixel & 0xFF;
    }
}
void update_live_feed(){
    const uint8_t *new_image = read_camera_frame();
    if(new_image != NULL){
        image = new_image;
        display_image(image);
    }
    else{
        image = NULL;
    }
}
static bool save_image(const uint8_t *frame, const gps_fix_t *fix){
    if(!sd_ready || frame == NULL || fix == NULL || photo_count >= MAX_PHOTOS){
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
    result = f_write(&file, frame, IMAGE_SIZE, &bytes_written);
    if(result != FR_OK || bytes_written != IMAGE_SIZE){
        printf("IMAGE WRITE FAILED\n");
        f_close(&file);
        f_unlink(filename);
        return false;
    }
    gps_process();
    UINT gps_bytes_written = 0;
    result = f_write(&file, fix, GPS_SIZE, &gps_bytes_written);
    FRESULT close_result = f_close(&file);
    if(result != FR_OK || close_result != FR_OK || gps_bytes_written != GPS_SIZE){
        printf("GPS WRITE FAILED\n");
        f_unlink(filename);
        return false;
    }
    photo_count++;
    current_photo = photo_count;
    uint32_t elapsed = time_us_32() - start;
    printf("Saved %s\n", filename);
    printf("Image bytes: %lu\n", (unsigned long)bytes_written);
    printf("GPS bytes: %lu\n", (unsigned long)gps_bytes_written);
    printf("Save time: %lu us\n", (unsigned long)elapsed);
    printf("Total photos: %lu\n", (unsigned long)photo_count);
    print_gps(fix);
    return true;
}
bool capture_photo(){
    gps_fix_t fix = {0};
    gps_process();
    gps_copy(&fix);
    if(fix.age_ms > GPS_MAX_AGE_MS){
        fix.position_valid = false;
        fix.utc_valid = false;
    }
    if(save_image(image, &fix)){
        draw_gps_overlay(&fix, image);
        return true;
    }
    return false;
}
static bool save_filtered_photo(){
    if(!gallery_mode || !blue_filter){
        printf("NO FILTERED PHOTO TO SAVE\n");
        return false;
    }
    uint8_t *gallery_buffer = get_gallery_buffer();
    if(save_image(gallery_buffer, &gallery_fix)){
        blue_filter = false;
        printf("FILTERED PHOTO SAVED\n");
        return true;
    }
    return false;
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
    FSIZE_t file_size = f_size(&file);
    if(file_size != IMAGE_SIZE && file_size != PHOTO_SIZE){
        printf("INVALID PHOTO SIZE\n");
        f_close(&file);
        return false;
    }
    UINT bytes_read = 0;
    result = f_read(&file, gallery_buffer, IMAGE_SIZE, &bytes_read);
    if(result != FR_OK || bytes_read != IMAGE_SIZE){
        printf("IMAGE READ FAILED\n");
        f_close(&file);
        return false;
    }
    gps_fix_t loaded_fix = {.age_ms = UINT32_MAX};
    if(file_size == PHOTO_SIZE){
        UINT gps_bytes_read = 0;
        result = f_read(&file, &loaded_fix, GPS_SIZE, &gps_bytes_read);
        if(result != FR_OK || gps_bytes_read != GPS_SIZE){
            printf("GPS READ FAILED\n");
            f_close(&file);
            return false;
        }
    }
    FRESULT close_result = f_close(&file);
    if(close_result != FR_OK){
        printf("PHOTO CLOSE FAILED\n");
        return false;
    }
    gallery_fix = loaded_fix;
    uint32_t elapsed = time_us_32() - start;
    blue_filter = false;
    display_image(gallery_buffer);
    draw_gps_overlay(&gallery_fix, gallery_buffer);
    printf("Loaded %s\n", filename);
    printf("Load time: %lu us\n", (unsigned long)elapsed);
    printf("Photo %lu of %lu\n", (unsigned long)current_photo, (unsigned long)photo_count);
    print_gps(&gallery_fix);
    return true;
}
static bool delete_photo(){
    if(!sd_ready || !gallery_mode || current_photo == 0 || current_photo > photo_count){
        printf("NO PHOTO TO DELETE\n");
        return false;
    }
    char filename[20];
    char old_filename[20];
    char new_filename[20];
    uint32_t start = time_us_32();
    photo_filename(filename, current_photo);
    FRESULT result = f_unlink(filename);
    if(result != FR_OK){
        printf("PHOTO DELETE FAILED: %d\n", result);
        return false;
    }
    printf("Deleted %s\n", filename);
    for(uint32_t i = current_photo + 1; i <= photo_count; i++){
        photo_filename(old_filename, i);
        photo_filename(new_filename, i - 1);
        result = f_rename(old_filename, new_filename);
        if(result != FR_OK){
            printf("PHOTO RENAME FAILED: %d\n", result);
            printf("SD OPERATIONS DISABLED\n");
            sd_ready = false;
            gallery_mode = false;
            live_feed = true;
            blue_filter = false;
            image = NULL;
            return false;
        }
        gps_process();
    }
    photo_count--;
    blue_filter = false;
    uint32_t elapsed = time_us_32() - start;
    printf("Delete time: %lu us\n", (unsigned long)elapsed);
    printf("Total photos: %lu\n", (unsigned long)photo_count);
    if(photo_count == 0){
        current_photo = 0;
        gallery_mode = false;
        live_feed = true;
        image = NULL;
        gallery_fix = (gps_fix_t){.age_ms = UINT32_MAX};
        printf("NO SAVED PHOTOS\n");
        return true;
    }
    if(current_photo > photo_count){
        current_photo = photo_count;
    }
    if(!load_photo()){
        gallery_mode = false;
        live_feed = true;
        image = NULL;
    }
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
        if(sd_ready && live_feed && image != NULL){
            if(capture_photo()){
                live_feed = false;
                gallery_mode = false;
            }
        }
    }
    else if(key == '2'){
        if(sd_ready && photo_count > 0){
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
                gallery_mode = false;
                live_feed = true;
                blue_filter = false;
                image = NULL;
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
                gallery_mode = false;
                live_feed = true;
                blue_filter = false;
                image = NULL;
            }
        }
    }
    else if(key == '4'){
        gallery_mode = false;
        live_feed = true;
        blue_filter = false;
        image = NULL;
        printf("Returning to live feed\n");
    }
    else if(key == '5'){
        if(gallery_mode && photo_count > 0){
            if(!blue_filter){
                uint8_t *gallery_buffer = get_gallery_buffer();
                apply_blue_filter(gallery_buffer);
                display_image(gallery_buffer);
                draw_gps_overlay(&gallery_fix, gallery_buffer);
                blue_filter = true;
                printf("Blue filter: ON\n");
            }
            else{
                if(load_photo()){
                    printf("Blue filter: OFF\n");
                }
                else{
                    gallery_mode = false;
                    live_feed = true;
                    blue_filter = false;
                    image = NULL;
                }
            }
        }
    }
    else if(key == '6'){
        save_filtered_photo();
    }
    else if(key == 'B'){
        delete_photo();
    }
    if(live_feed){
        update_live_feed();
    }
}
