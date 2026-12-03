#include <stdio.h>
#include "pico/stdlib.h"
#include "gps.h"
#include "camera.h"

#define GPS_INTERVAL_US 10000

int main() {
    stdio_init_all();
    gps_init();
    init_camera_system();

    uint64_t next_gps_process = time_us_64();

    while (true) {
        uint64_t now = time_us_64();
        if (now >= next_gps_process) {
            gps_process();
            next_gps_process = now + GPS_INTERVAL_US;
        }
        tight_loop_contents();
    }
}
