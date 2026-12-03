// #include <stdio.h>
// #include <stdlib.h>
// #include <string.h>

// #include "pico/stdlib.h"
// #include "hardware/spi.h"
// #include "hardware/dma.h"

// #include "ff.h"
// #include "diskio.h"
// #include "lcd.h"
// #include "photo.h"

// #define IMAGE_WIDTH  240
// #define IMAGE_HEIGHT 320
// #define IMAGE_SIZE   (IMAGE_WIDTH * IMAGE_HEIGHT * 2)

// extern int DMA_CH_LCD;

// static FATFS fs;
// static FIL file;

// static uint8_t image_buffer[IMAGE_SIZE];

// int main(void)
// {
//     stdio_init_all();

//     sleep_ms(2000);

//     FRESULT result;

//     UINT bytes_written;
//     UINT bytes_read;

//     /***********************************************************/
//     // Initialize LCD

//     printf("Initializing LCD...\r\n");

//     init_spi_lcd();
//     init_dma_lcd();
//     LCD_Setup();

//     /***********************************************************/
//     // Mount SD card

//     printf("Mounting SD card...\r\n");

//     result = f_mount(&fs, "0:", 1);

//     if (result != FR_OK) {
//         printf("Mount failed: %d\r\n", result);
//         return 1;
//     }

//     printf("SD card mounted successfully!\r\n");

//     /***********************************************************/
//     // Create photo file

//     printf("Creating photo.bin...\r\n");

//     result = f_open(
//         &file,
//         "0:/photo.bin",
//         FA_CREATE_ALWAYS | FA_WRITE
//     );

//     if (result != FR_OK) {
//         printf("File creation failed: %d\r\n", result);
//         return 1;
//     }

//     /***********************************************************/
//     // Write photo to SD card

//     printf("Writing photo to SD card...\r\n");

//     result = f_write(
//         &file,
//         photo,
//         IMAGE_SIZE,
//         &bytes_written
//     );

//     if (result != FR_OK || bytes_written != IMAGE_SIZE) {
//         printf("Photo write failed: %d\r\n", result);
//         printf("Bytes written: %u\r\n", bytes_written);
//         f_close(&file);
//         return 1;
//     }

//     result = f_close(&file);

//     if (result != FR_OK) {
//         printf("File close failed: %d\r\n", result);
//         return 1;
//     }

//     printf("Bytes written: %u\r\n", bytes_written);
//     printf("Photo saved successfully!\r\n");

//     /***********************************************************/
//     // Clear image buffer

//     memset(image_buffer, 0, IMAGE_SIZE);

//     /***********************************************************/
//     // Open photo file for reading

//     printf("Opening photo.bin...\r\n");

//     result = f_open(
//         &file,
//         "0:/photo.bin",
//         FA_READ
//     );

//     if (result != FR_OK) {
//         printf("File open failed: %d\r\n", result);
//         return 1;
//     }

//     /***********************************************************/
//     // Read photo from SD card

//     printf("Reading photo from SD card...\r\n");

//     result = f_read(
//         &file,
//         image_buffer,
//         IMAGE_SIZE,
//         &bytes_read
//     );

//     if (result != FR_OK || bytes_read != IMAGE_SIZE) {
//         printf("Photo read failed: %d\r\n", result);
//         printf("Bytes read: %u\r\n", bytes_read);
//         f_close(&file);
//         return 1;
//     }

//     result = f_close(&file);

//     if (result != FR_OK) {
//         printf("File close failed: %d\r\n", result);
//         return 1;
//     }

//     printf("Bytes read: %u\r\n", bytes_read);

//     /***********************************************************/
//     // Verify retrieved image

//     printf("Verifying image data...\r\n");

//     if (memcmp(photo, image_buffer, IMAGE_SIZE) != 0) {
//         printf("ERROR: Image data does not match!\r\n");
//         return 1;
//     }

//     printf("Image verification PASSED!\r\n");

//     /***********************************************************/
//     // Display retrieved image on LCD

//     printf("Displaying image from SD card...\r\n");

//     lcddev.select(1);

//     LCD_SetWindow(
//         0,
//         0,
//         IMAGE_WIDTH - 1,
//         IMAGE_HEIGHT - 1
//     );

//     LCD_WriteData16_Prepare();

//     dma_channel_set_read_addr(
//         DMA_CH_LCD,
//         image_buffer,
//         false
//     );

//     dma_channel_set_trans_count(
//         DMA_CH_LCD,
//         IMAGE_SIZE,
//         true
//     );

//     dma_channel_wait_for_finish_blocking(DMA_CH_LCD);

//     LCD_WriteData16_End();

//     lcddev.select(0);

//     /***********************************************************/

//     printf("Image displayed successfully!\r\n");
//     printf("SD card and LCD integration test PASSED!\r\n");

//     while (true) {
//         tight_loop_contents();
//     }
// }