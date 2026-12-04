#ifndef CONTROLLER_H
#define CONTROLLER_H
#include "pico/stdlib.h"
#define COL1 9
#define COL2 8
#define COL3 7
#define COL4 6
#define ROW1 5
#define ROW2 4
#define ROW3 3
#define ROW4 2
extern uint32_t photo_count;
extern uint32_t current_photo;
extern bool gallery_mode;
extern bool live_feed;
void init_keypad(void);
void keypad_irq(uint gpio, uint32_t events);
bool init_controller(void);
void update_live_feed(void);
bool capture_photo(void);
bool load_photo(void);
void update_controller(void);
#endif