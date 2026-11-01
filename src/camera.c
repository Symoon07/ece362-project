#include "camera.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include "hardware/clocks.h"

void init_camera_system() {
    // init i2c / SCCD periperal 
    i2c_init(CAM_SCCD, 100 * 100); // 100k (see ov7670 warning)
    sleep_ms(1);
    
    // and bus
    gpio_set_function(CAM_SDA, GPIO_FUNC_I2C);
    gpio_set_function(CAM_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(CAM_SDA);
    gpio_pull_up(CAM_SCL);

    sleep_ms(1);

    // init "system" pins, will by default configure them as out, default = 0
    gpio_init(CAM_RESET); 
    gpio_init(CAM_PWDN);

    sleep_ms(1);

    // clock gen
    // the camera requires we provide it with a 24mhz clock so that it can do its job
    // the usb device provides a 48mhz clock, so we can just
    // div that by 2
    clock_gpio_init(
        CAM_XCLK,
        CLOCKS_CLK_GPOUT0_CTRL_AUXSRC_VALUE_CLKSRC_PLL_USB,
        2.0f
    );

    sleep_ms(10); // wait for pll to unfry itself
    
    // start cam
    gpio_put(CAM_RESET, 1);
    sleep_ms(1000); // wait for camera to become ready

    // init microcontroller side peripherals to be able to read data
    pio_dma_init();
    // set camera parameters from input
    set_camera_params(QVGA, RGB565);
}

void pio_dma_init() {}

void set_camera_params(int mode, int format) {
    if (mode != DONTCHANGE) set_size_mode(mode);
    if (format != DONTCHANGE) set_output_format(format);
}

void set_size_mode(int mode) {}

void set_output_format(int format) {}


// camera config helper functions

int write_to_cam_reg(OV7670_command command) {

}

int read_from_cam_reg(uint8_t reg) {

}

int write_list_to_cam(OV7670_command* list) {
    // use end of data marker
    int i = 0;
    while (list[i].reg <= OV7670_REG_LAST) {
        // valid reg, write
        write_to_cam_reg(list[i]);
        sleep_ms(10); // wait a bit
    }
    sleep_ms(10);
}