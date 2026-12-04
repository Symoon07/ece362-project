#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/dma.h"
#include "sd_driver.h"
static int dma_tx_chan = -1;
static int dma_rx_chan = -1;
static dma_channel_config tx_config;
static dma_channel_config rx_config;
static dma_channel_config tx_write_config;
static dma_channel_config rx_discard_config;
static const uint8_t dummy = 0xFF;
static uint8_t discard;
static uint8_t sd_transfer(uint8_t tx){
    uint8_t rx;
    spi_write_read_blocking(spi1, &tx, &rx, 1);
    return rx;
}
static void sd_select(void){
    gpio_put(SD_CS, 0);
    sd_transfer(0xFF);
}
static void sd_deselect(void){
    while(spi_is_busy(spi1));
    gpio_put(SD_CS, 1);
    sd_transfer(0xFF);
}
static void sd_spi_init(void){
    gpio_init(SD_CS);
    gpio_put(SD_CS, 1);
    gpio_set_dir(SD_CS, GPIO_OUT);
    spi_init(spi1, SD_INIT_BAUD);
    spi_set_format(spi1, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);
    gpio_set_function(SD_MISO, GPIO_FUNC_SPI);
    gpio_set_function(SD_SCK, GPIO_FUNC_SPI);
    gpio_set_function(SD_MOSI, GPIO_FUNC_SPI);
    gpio_pull_up(SD_MISO);
}
static bool sd_dma_init(void){
    if(dma_tx_chan >= 0 && dma_rx_chan >= 0){
        return true;
    }
    dma_tx_chan = dma_claim_unused_channel(false);
    if(dma_tx_chan < 0){
        return false;
    }
    dma_rx_chan = dma_claim_unused_channel(false);
    if(dma_rx_chan < 0){
        dma_channel_unclaim(dma_tx_chan);
        dma_tx_chan = -1;
        return false;
    }
    tx_config = dma_channel_get_default_config(dma_tx_chan);
    rx_config = dma_channel_get_default_config(dma_rx_chan);
    channel_config_set_transfer_data_size(&tx_config, DMA_SIZE_8);
    channel_config_set_transfer_data_size(&rx_config, DMA_SIZE_8);
    channel_config_set_read_increment(&tx_config, false);
    channel_config_set_write_increment(&tx_config, false);
    channel_config_set_read_increment(&rx_config, false);
    channel_config_set_write_increment(&rx_config, true);
    channel_config_set_dreq(&tx_config, spi_get_dreq(spi1, true));
    channel_config_set_dreq(&rx_config, spi_get_dreq(spi1, false));
    tx_write_config = tx_config;
    rx_discard_config = rx_config;
    channel_config_set_read_increment(&tx_write_config, true);
    channel_config_set_write_increment(&rx_discard_config, false);
    printf("DMA TX channel: %d\n", dma_tx_chan);
    printf("DMA RX channel: %d\n", dma_rx_chan);
    return true;
}
static bool sd_dma_read(uint8_t *buffer, size_t len){
    if(dma_tx_chan < 0 || dma_rx_chan < 0 || buffer == NULL || len == 0){
        return false;
    }
    while(spi_is_busy(spi1));
    while(spi_is_readable(spi1)){
        (void)spi_get_hw(spi1)->dr;
    }
    dma_channel_configure(dma_rx_chan, &rx_config, buffer, &spi_get_hw(spi1)->dr, len, false);
    dma_channel_configure(dma_tx_chan, &tx_config, &spi_get_hw(spi1)->dr, &dummy, len, false);
    dma_start_channel_mask((1u << dma_rx_chan) | (1u << dma_tx_chan));
    absolute_time_t timeout = make_timeout_time_ms(100);
    while(dma_channel_is_busy(dma_rx_chan) || dma_channel_is_busy(dma_tx_chan)){
        if(time_reached(timeout)){
            dma_channel_abort(dma_tx_chan);
            dma_channel_abort(dma_rx_chan);
            while(spi_is_busy(spi1));
            while(spi_is_readable(spi1)){
                (void)spi_get_hw(spi1)->dr;
            }
            printf("DMA read timeout\n");
            return false;
        }
        tight_loop_contents();
    }
    while(spi_is_busy(spi1));
    return true;
}
static bool sd_dma_write(const uint8_t *buffer, size_t len){
    if(dma_tx_chan < 0 || dma_rx_chan < 0 || buffer == NULL || len == 0){
        return false;
    }
    while(spi_is_busy(spi1));
    while(spi_is_readable(spi1)){
        (void)spi_get_hw(spi1)->dr;
    }
    dma_channel_configure(dma_rx_chan, &rx_discard_config, &discard, &spi_get_hw(spi1)->dr, len, false);
    dma_channel_configure(dma_tx_chan, &tx_write_config, &spi_get_hw(spi1)->dr, buffer, len, false);
    dma_start_channel_mask((1u << dma_rx_chan) | (1u << dma_tx_chan));
    absolute_time_t timeout = make_timeout_time_ms(100);
    while(dma_channel_is_busy(dma_rx_chan) || dma_channel_is_busy(dma_tx_chan)){
        if(time_reached(timeout)){
            dma_channel_abort(dma_tx_chan);
            dma_channel_abort(dma_rx_chan);
            while(spi_is_busy(spi1));
            while(spi_is_readable(spi1)){
                (void)spi_get_hw(spi1)->dr;
            }
            printf("DMA write timeout\n");
            return false;
        }
        tight_loop_contents();
    }
    while(spi_is_busy(spi1));
    return true;
}
static uint8_t sd_command(uint8_t cmd, uint32_t arg, uint8_t crc){
    sd_select();
    sd_transfer(0x40 | cmd);
    sd_transfer((arg >> 24) & 0xFF);
    sd_transfer((arg >> 16) & 0xFF);
    sd_transfer((arg >> 8) & 0xFF);
    sd_transfer(arg & 0xFF);
    sd_transfer(crc | 0x01);
    for(int i = 0; i < 100; i++){
        uint8_t response = sd_transfer(0xFF);
        if((response & 0x80) == 0){
            return response;
        }
    }
    return 0xFF;
}
static uint32_t sd_read_response(void){
    uint32_t response = 0;
    for(int i = 0; i < 4; i++){
        response = (response << 8) | sd_transfer(0xFF);
    }
    return response;
}
bool sd_init(void){
    sd_spi_init();
    sleep_ms(250);
    gpio_put(SD_CS, 1);
    for(int i = 0; i < 20; i++){
        sd_transfer(0xFF);
    }
    uint8_t response = 0xFF;
    printf("Sending CMD0\n");
    for(int i = 0; i < 20; i++){
        response = sd_command(0, 0, 0x95);
        sd_deselect();
        printf("CMD0: 0x%02X\n", response);
        if(response == 0x01){
            break;
        }
        sleep_ms(50);
    }
    if(response != 0x01){
        printf("CMD0 failed\n");
        return false;
    }
    response = sd_command(8, 0x000001AA, 0x87);
    printf("CMD8: 0x%02X\n", response);
    if(response != 0x01){
        sd_deselect();
        printf("CMD8 failed\n");
        return false;
    }
    uint32_t r7 = sd_read_response();
    sd_deselect();
    printf("R7: 0x%08lX\n", (unsigned long)r7);
    if((r7 & 0xFFF) != 0x1AA){
        printf("Voltage check failed\n");
        return false;
    }
    absolute_time_t timeout = make_timeout_time_ms(3000);
    do{
        response = sd_command(55, 0, 0x01);
        sd_deselect();
        if(response != 0x01 && response != 0x00){
            printf("CMD55 failed: 0x%02X\n", response);
            return false;
        }
        response = sd_command(41, 0x40000000, 0x01);
        sd_deselect();
        printf("ACMD41: 0x%02X\n", response);
        if(response == 0x00){
            break;
        }
        sleep_ms(10);
    }while(!time_reached(timeout));
    if(response != 0x00){
        printf("ACMD41 failed\n");
        return false;
    }
    response = sd_command(58, 0, 0x01);
    printf("CMD58: 0x%02X\n", response);
    if(response != 0x00){
        sd_deselect();
        printf("CMD58 failed\n");
        return false;
    }
    uint32_t ocr = sd_read_response();
    sd_deselect();
    printf("OCR: 0x%08lX\n", (unsigned long)ocr);
    if(!(ocr & 0x80000000)){
        printf("SD card not ready\n");
        return false;
    }
    if(!(ocr & 0x40000000)){
        printf("SDHC/SDXC card required\n");
        return false;
    }
    uint32_t baud = spi_set_baudrate(spi1, SD_RUN_BAUD);
    printf("SPI baud rate: %lu Hz\n", (unsigned long)baud);
    printf("SD card initialized successfully\n");
    if(!sd_dma_init()){
        printf("DMA initialization failed\n");
        return false;
    }
    return true;
}
bool sd_read_sector(uint32_t sector, uint8_t *buffer){
    if(buffer == NULL){
        return false;
    }
    uint8_t response = sd_command(17, sector, 0x01);
    if(response != 0x00){
        sd_deselect();
        printf("CMD17 failed: 0x%02X\n", response);
        return false;
    }
    absolute_time_t timeout = make_timeout_time_ms(500);
    uint8_t token;
    do{
        token = sd_transfer(0xFF);
        if(token != 0xFF){
            break;
        }
    }while(!time_reached(timeout));
    if(token != 0xFE){
        sd_deselect();
        printf("Data token failed: 0x%02X\n", token);
        return false;
    }
    if(!sd_dma_read(buffer, SD_SECTOR_SIZE)){
        sd_deselect();
        return false;
    }
    sd_transfer(0xFF);
    sd_transfer(0xFF);
    sd_deselect();
    return true;
}
bool sd_write_sector(uint32_t sector, const uint8_t *buffer){
    if(buffer == NULL){
        return false;
    }
    uint8_t response = sd_command(24, sector, 0x01);
    if(response != 0x00){
        sd_deselect();
        printf("CMD24 failed: 0x%02X\n", response);
        return false;
    }
    sd_transfer(0xFF);
    sd_transfer(0xFE);
    if(!sd_dma_write(buffer, SD_SECTOR_SIZE)){
        sd_deselect();
        return false;
    }
    sd_transfer(0xFF);
    sd_transfer(0xFF);
    absolute_time_t timeout = make_timeout_time_ms(500);
    do{
        response = sd_transfer(0xFF);
        if(response != 0xFF){
            break;
        }
    }while(!time_reached(timeout));
    bool accepted = (response & 0x1F) == 0x05;
    timeout = make_timeout_time_ms(1000);
    do{
        response = sd_transfer(0xFF);
        if(response == 0xFF){
            sd_deselect();
            if(!accepted){
                printf("Write rejected\n");
            }
            return accepted;
        }
    }while(!time_reached(timeout));
    sd_deselect();
    printf("Write timeout\n");
    return false;
}