#include "camera.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"
#include "hardware/clocks.h"
#include "hardware/pwm.h"
#include "hardware/dma.h"
#include "camera_capture.pio.h"

static uint32_t frame_buffer[2][BYTES_PER_FRAME / sizeof(uint32_t)];
static int write_frame_id = 0;
static int camera_mode = DONTCHANGE;

static PIO camera_pio;
static uint pio_state_machine;
static uint pio_offset;
static int dma_channel = -1;

static bool pio_dma_init(void);

bool init_camera_system(void) {
    if (dma_channel >= 0 && camera_mode != DONTCHANGE) return true;

    i2c_init(CAM_SCCD, 100 * 1000);
    gpio_set_function(CAM_SDA, GPIO_FUNC_I2C);
    gpio_set_function(CAM_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(CAM_SDA);
    gpio_pull_up(CAM_SCL);

    gpio_init(CAM_RESET);
    gpio_init(CAM_PWDN);
    gpio_set_dir(CAM_RESET, GPIO_OUT);
    gpio_set_dir(CAM_PWDN, GPIO_OUT);

    // GPIO14 uses PWM for XCLK (25 MHz at the Proton's 150 MHz).
    uint slice = pwm_gpio_to_slice_num(CAM_XCLK);
    uint period = (clock_get_hz(clk_sys) + 12000000) / 24000000;
    pwm_config config = pwm_get_default_config();
    pwm_config_set_wrap(&config, period - 1);
    pwm_init(slice, &config, false);
    pwm_set_gpio_level(CAM_XCLK, period / 2);
    gpio_set_function(CAM_XCLK, GPIO_FUNC_PWM);
    pwm_set_enabled(slice, true);

    sleep_ms(10);
    gpio_put(CAM_RESET, 1);
    sleep_ms(100);

    if (read_from_cam_reg(OV7670_REG_PID) != 0x76) return false;
    if (write_to_cam_reg((OV7670_command){OV7670_REG_COM7, OV7670_COM7_RESET}) < 0) return false;
    sleep_ms(10);

    const OV7670_command timing[] = {
        {OV7670_REG_DBLV, 0},
        {OV7670_REG_CLKRC, 0},
        {0xFF, 0xFF}
    };

    if (write_list_to_cam(timing) < 0) return false;
    if (!set_output_format(RGB565)) return false;
    if (write_list_to_cam(OV7670_init) < 0) return false;
    if (!set_size_mode(QVGA)) return false;
    return pio_dma_init();
}

static bool pio_dma_init(void) {
    if (dma_channel >= 0) return true;

    _Static_assert(CAM_PCLK - CAM_D0 == camera_capture_pclk &&
                   CAM_VSYNC - CAM_D0 == camera_capture_vsync &&
                   CAM_HREF - CAM_D0 == camera_capture_href, "camera PIO pin offsets");

    uint pin_count = CAM_HREF - CAM_D0 + 1;
    if (!pio_claim_free_sm_and_add_program_for_gpio_range(&camera_capture_program,
            &camera_pio, &pio_state_machine, &pio_offset, CAM_D0, pin_count, true)) return false;

    dma_channel = dma_claim_unused_channel(false);
    if (dma_channel < 0) {
        pio_remove_program_and_unclaim_sm(&camera_capture_program, camera_pio, pio_state_machine, pio_offset);
        return false;
    }

    pio_sm_config config = camera_capture_program_get_default_config(pio_offset);
    sm_config_set_in_pins(&config, CAM_D0);
    sm_config_set_jmp_pin(&config, CAM_HREF);
    sm_config_set_in_shift(&config, true, true, 32);
    pio_sm_init(camera_pio, pio_state_machine, pio_offset, &config);
    pio_sm_set_consecutive_pindirs(camera_pio, pio_state_machine, CAM_D0, pin_count, false);
    for (uint pin = CAM_D0; pin <= CAM_HREF; pin++) pio_gpio_init(camera_pio, pin);

    dma_channel_config dma_config = dma_channel_get_default_config(dma_channel);
    channel_config_set_transfer_data_size(&dma_config, DMA_SIZE_32);
    channel_config_set_read_increment(&dma_config, false);
    channel_config_set_write_increment(&dma_config, true);
    channel_config_set_dreq(&dma_config, pio_get_dreq(camera_pio, pio_state_machine, false));
    dma_channel_configure(dma_channel, &dma_config, NULL, &camera_pio->rxf[pio_state_machine], 0, false);
    return true;
}

const uint8_t* read_camera_frame(void) {
    if (dma_channel < 0 || camera_mode == DONTCHANGE) return NULL;

    uint height = camera_mode == QVGA ? FRAME_H : FRAME_H / 2;
    uint words = BYTES_PER_FRAME / sizeof(uint32_t);
    if (camera_mode == QQVGA) words /= 4;

    pio_sm_clear_fifos(camera_pio, pio_state_machine);
    pio_sm_restart(camera_pio, pio_state_machine);
    pio_sm_exec(camera_pio, pio_state_machine, pio_encode_jmp(pio_offset));
    pio_sm_put(camera_pio, pio_state_machine, height - 1);

    uint32_t* frame = frame_buffer[write_frame_id];
    dma_channel_set_write_addr(dma_channel, frame, false);
    dma_channel_set_trans_count(dma_channel, words, true);
    pio_sm_set_enabled(camera_pio, pio_state_machine, true);

    absolute_time_t deadline = make_timeout_time_ms(500);
    while (pio_sm_get_pc(camera_pio, pio_state_machine) != pio_offset + camera_capture_offset_done ||
            dma_channel_is_busy(dma_channel)) {
        if (time_reached(deadline)) {
            pio_sm_set_enabled(camera_pio, pio_state_machine, false);
            dma_channel_abort(dma_channel);
            return NULL;
        }
        tight_loop_contents();
    }
    pio_sm_set_enabled(camera_pio, pio_state_machine, false);
    if (!pio_sm_is_rx_fifo_empty(camera_pio, pio_state_machine)) return NULL;

    write_frame_id ^= 1;
    return (const uint8_t*)frame;
}

bool set_camera_params(int mode, int format) {
    if (mode != DONTCHANGE && mode != QVGA && mode != QQVGA) return false;
    if (format != DONTCHANGE && !set_output_format(format)) return false;
    if (mode != DONTCHANGE && !set_size_mode(mode)) return false;
    return true;
}

bool set_size_mode(int mode) {
    if (mode != QVGA && mode != QQVGA) return false;

    int scale = mode == QVGA ? 1 : 2;
    int hstart = mode == QVGA ? 174 : 186;
    int vstart = mode == QVGA ? 10 : 11;
    int hstop = (hstart + 640) % 784;
    int vstop = vstart + 480;

    int xsc = read_from_cam_reg(OV7670_REG_SCALING_XSC);
    int ysc = read_from_cam_reg(OV7670_REG_SCALING_YSC);
    if (xsc < 0 || ysc < 0) return false;

    const OV7670_command size_regs[] = {
        {OV7670_REG_COM3, OV7670_COM3_DCWEN},
        {OV7670_REG_COM14, 0x18 + scale},
        {OV7670_REG_SCALING_DCWCTR, 0x11 * scale},
        {OV7670_REG_SCALING_PCLK_DIV, 0xF0 + scale},
        {OV7670_REG_SCALING_XSC, (xsc & 0x80) | 0x20},
        {OV7670_REG_SCALING_YSC, (ysc & 0x80) | 0x20},
        {OV7670_REG_HSTART, hstart >> 3},
        {OV7670_REG_HSTOP, hstop >> 3},
        {OV7670_REG_HREF, (mode == QVGA ? 0 : 0x80) | ((hstop & 7) << 3) | (hstart & 7)},
        {OV7670_REG_VSTART, vstart >> 2},
        {OV7670_REG_VSTOP, vstop >> 2},
        {OV7670_REG_VREF, ((vstop & 3) << 2) | (vstart & 3)},
        {OV7670_REG_SCALING_PCLK_DELAY, 2},
        {0xFF, 0xFF}
    };

    camera_mode = DONTCHANGE;
    if (write_list_to_cam(size_regs) < 0) return false;
    sleep_ms(300);
    camera_mode = mode;
    return true;
}

bool set_output_format(int format) {
    if (format != RGB565) return false;
    if (write_list_to_cam(OV7670_rgb) == 0) return true;
    camera_mode = DONTCHANGE;
    return false;
}


// camera config helper functions

int write_to_cam_reg(OV7670_command command) {
    uint8_t data[] = {command.reg, command.value};
    int result = i2c_write_timeout_us(CAM_SCCD, OV7670_ADDR, data, sizeof(data), false, 10000);
    if (result < 0) return result;
    return result == sizeof(data) ? 0 : PICO_ERROR_GENERIC;
}

int read_from_cam_reg(uint8_t reg) {
    uint8_t value;
    int result = i2c_write_timeout_us(CAM_SCCD, OV7670_ADDR, &reg, 1, false, 10000);
    if (result != 1) return result < 0 ? result : PICO_ERROR_GENERIC;
    result = i2c_read_timeout_us(CAM_SCCD, OV7670_ADDR, &value, 1, false, 10000);
    if (result != 1) return result < 0 ? result : PICO_ERROR_GENERIC;
    return value;
}

int write_list_to_cam(const OV7670_command* list) {
    for (int i = 0; list[i].reg <= OV7670_REG_LAST; i++) {
        int result = write_to_cam_reg(list[i]);
        if (result < 0) return result;
        sleep_ms(1);
    }
    return 0;
}
uint8_t *get_gallery_buffer(void){
    return (uint8_t *)frame_buffer[write_frame_id];
}
