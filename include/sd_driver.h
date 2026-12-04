#ifndef SD_DRIVER_H
#define SD_DRIVER_H
#include "pico/stdlib.h"
#define SD_MISO 40
#define SD_CS 41
#define SD_SCK 42
#define SD_MOSI 43
#define SD_INIT_BAUD 400000
#define SD_RUN_BAUD 12000000
#define SD_SECTOR_SIZE 512
bool sd_init(void);
bool sd_read_sector(uint32_t sector, uint8_t *buffer);
bool sd_write_sector(uint32_t sector, const uint8_t *buffer);
#endif