#include "pico/stdlib.h"
#include "hardware/spi.h"
#include <stdio.h>
#include <string.h>
#include <math.h>  
#include "hardware/dma.h"
#include "lcd.h" 
#include "photo.h"

#define PIN_SDI 39   
#define PIN_SCK 38

#define CS_NUM  37
#define DC_NUM    35
#define RESET_NUM 34
#define RAM_ADDR photo


//#define PIN_CS x
int DMA_CH_LCD;
//#define DMA_CH_BUFFER x
//#define SCREEN_ADDR x
//#define RAM_ADDR x 
lcd_dev_t lcddev;

spi_inst_t *SPI = spi0; // using spi0 for display and spi1 for sd card


#define CS_HIGH  do { gpio_put(CS_NUM, 1); } while(0)
#define CS_LOW   do { gpio_put(CS_NUM, 0); } while(0)
#define RESET_HIGH do { gpio_put(RESET_NUM, 1); } while(0)
#define RESET_LOW  do { gpio_put(RESET_NUM, 0); } while(0)
#define DC_HIGH do { gpio_put(DC_NUM, 1); } while(0)
#define DC_LOW  do { gpio_put(DC_NUM, 0); } while(0)

void LCD_SetWindow(uint16_t xStart, uint16_t yStart,
                   uint16_t xEnd, uint16_t yEnd);

void LCD_WriteData16_Prepare(void);
void LCD_WriteData16(u16 data);
void LCD_WriteData16_End(void);
void init_dma(void);
void draw_image(const uint8_t *buffer);

void init_spi_lcd() {
    gpio_set_function(CS_NUM, GPIO_FUNC_SIO);
    gpio_set_function(DC_NUM, GPIO_FUNC_SIO);
    gpio_set_function(RESET_NUM, GPIO_FUNC_SIO);

    gpio_set_dir(CS_NUM, GPIO_OUT);
    gpio_set_dir(DC_NUM, GPIO_OUT);
    gpio_set_dir(RESET_NUM, GPIO_OUT);

    gpio_put(CS_NUM, 1); // CS high
    gpio_put(DC_NUM, 0); // DC low
    gpio_put(RESET_NUM, 1); // nRESET high

    // initialize SPI1 with 48 MHz clock
    gpio_set_function(PIN_SCK, GPIO_FUNC_SPI);
    gpio_set_function(PIN_SDI, GPIO_FUNC_SPI);
    spi_init(spi0, 40 * 1000 * 1000);
    spi_set_format(spi0, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST); 
}

static void tft_select(int val)
{
    while (spi_is_busy(SPI));

    if (val == 0) {
        CS_HIGH;
    } else {
        CS_LOW;
    }
}
// If val is non-zero, set nRESET low to reset the display.
static void tft_reset(int val)
{
    if (val) {
        RESET_LOW;
    } else {
        RESET_HIGH;
    }
}

// If
static void tft_reg_select(int val)
{
    while (spi_is_busy(SPI));

    if (val == 1) {
        DC_LOW;
    } else {
        DC_HIGH;
    }
}

void LCD_Clear(u16 Color)
{
    lcddev.select(1);
    unsigned int i,m;
    LCD_SetWindow(0,0,lcddev.width-1,lcddev.height-1);
    LCD_WriteData16_Prepare();
    for(i=0;i<lcddev.height;i++)
    {
        for(m=0;m<lcddev.width;m++)
        {
            LCD_WriteData16(Color);
        }
    }
    LCD_WriteData16_End();
    lcddev.select(0);
}


void LCD_Reset(void)
{
    lcddev.reset(1);      // Assert reset
    sleep_ms(100); // Wait
    lcddev.reset(0);      // De-assert reset
    sleep_ms(50);  // Wait
}


// Write to an LCD "register"
void LCD_WR_REG(uint8_t data)
{
    // Wait for SPI not busy
    while (spi_is_busy(SPI))
        ;
    // Select register mode
    lcddev.reg_select(1);
    // Write data to SPI
    spi_write_blocking(SPI, &data, 1);
}

// Write 8-bit data to the LCD
void LCD_WR_DATA(uint8_t data)
{
    // Wait for SPI not busy
    while (spi_is_busy(SPI))
        ;
    // Set to data mode
    lcddev.reg_select(0);
    // Write data to SPI
    spi_write_blocking(SPI, &data, 1);
}

// Prepare to write 16-bit data to the LCD
void LCD_WriteData16_Prepare(void)
{
    lcddev.reg_select(0);
}

void LCD_WriteData16_End(void)
{
    while (spi_is_busy(SPI));
}

// Write 16-bit data
void LCD_WriteData16(u16 data)
{
    uint8_t buf[2] = {
        (uint8_t)(data >> 8),
        (uint8_t)(data & 0xFF)
    };

    spi_write_blocking(SPI, buf, 2);
}

// Finish writing 16-bit data

// Select an LCD "register" and write 8-bit data to it.
void LCD_WriteReg(uint8_t LCD_Reg, uint16_t LCD_RegValue)
{
    LCD_WR_REG(LCD_Reg);
    LCD_WR_DATA(LCD_RegValue);
}

// Issue the "write RAM" command configured for the display.
void LCD_WriteRAM_Prepare(void)
{
    LCD_WR_REG(lcddev.wramcmd);
}

// Configure the lcddev fields for the display orientation.
void LCD_direction(u8 direction)
{
    lcddev.setxcmd=0x2A;
    lcddev.setycmd=0x2B;
    lcddev.wramcmd=0x2C;
    switch(direction){
    case 0:
        lcddev.width=LCD_W;
        lcddev.height=LCD_H;
        LCD_WriteReg(0x36,(1<<3)|(0<<6)|(0<<7));//BGR==1,MY==0,MX==0,MV==0
        break;
    case 1:
        lcddev.width=LCD_H;
        lcddev.height=LCD_W;
        LCD_WriteReg(0x36,(1<<3)|(0<<7)|(1<<6)|(1<<5));//BGR==1,MY==1,MX==0,MV==1
        break;
    case 2:
        lcddev.width=LCD_W;
        lcddev.height=LCD_H;
        LCD_WriteReg(0x36,(1<<3)|(1<<6)|(1<<7));//BGR==1,MY==0,MX==0,MV==0
        break;
    case 3:
        lcddev.width=LCD_H;
        lcddev.height=LCD_W;
        LCD_WriteReg(0x36,(1<<3)|(1<<7)|(1<<5));//BGR==1,MY==1,MX==0,MV==1
        break;
    default:break;
    }
}

// Do the initialization sequence for the display.
void LCD_Init(void (*reset)(int), void (*select)(int), void (*reg_select)(int))
{
    lcddev.reset = tft_reset;
    lcddev.select = tft_select;
    lcddev.reg_select = tft_reg_select;
    if (reset)
        lcddev.reset = reset;
    if (select)
        lcddev.select = select;
    if (reg_select)
        lcddev.reg_select = reg_select;
    lcddev.select(1);
    LCD_Reset();
    // Initialization sequence for 2.2inch ILI9341
    LCD_WR_REG(0xCF);
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0xD9); // C1
    LCD_WR_DATA(0X30);
    LCD_WR_REG(0xED);
    LCD_WR_DATA(0x64);
    LCD_WR_DATA(0x03);
    LCD_WR_DATA(0X12);
    LCD_WR_DATA(0X81);
    LCD_WR_REG(0xE8);
    LCD_WR_DATA(0x85);
    LCD_WR_DATA(0x10);
    LCD_WR_DATA(0x7A);
    LCD_WR_REG(0xCB);
    LCD_WR_DATA(0x39);
    LCD_WR_DATA(0x2C);
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x34);
    LCD_WR_DATA(0x02);
    LCD_WR_REG(0xF7);
    LCD_WR_DATA(0x20);
    LCD_WR_REG(0xEA);
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x00);
    LCD_WR_REG(0xC0);    // Power control
    LCD_WR_DATA(0x21);   // VRH[5:0]  //1B
    LCD_WR_REG(0xC1);    // Power control
    LCD_WR_DATA(0x12);   // SAP[2:0];BT[3:0] //01
    LCD_WR_REG(0xC5);    // VCM control
    LCD_WR_DATA(0x39);   // 3F
    LCD_WR_DATA(0x37);   // 3C
    LCD_WR_REG(0xC7);    // VCM control2
    LCD_WR_DATA(0XAB);   // B0
    LCD_WR_REG(0x36);    // Memory Access Control
    LCD_WR_DATA(0x48);
    LCD_WR_REG(0x3A);
    LCD_WR_DATA(0x55);
    LCD_WR_REG(0xB1);
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x1B);   // 1A
    LCD_WR_REG(0xB6);    // Display Function Control
    LCD_WR_DATA(0x0A);
    LCD_WR_DATA(0xA2);
    LCD_WR_REG(0xF2);    // 3Gamma Function Disable
    LCD_WR_DATA(0x00);
    LCD_WR_REG(0x26);    // Gamma curve selected
    LCD_WR_DATA(0x01);

    LCD_WR_REG(0xE0);     // Set Gamma
    LCD_WR_DATA(0x0F);
    LCD_WR_DATA(0x23);
    LCD_WR_DATA(0x1F);
    LCD_WR_DATA(0x0B);
    LCD_WR_DATA(0x0E);
    LCD_WR_DATA(0x08);
    LCD_WR_DATA(0x4B);
    LCD_WR_DATA(0XA8);
    LCD_WR_DATA(0x3B);
    LCD_WR_DATA(0x0A);
    LCD_WR_DATA(0x14);
    LCD_WR_DATA(0x06);
    LCD_WR_DATA(0x10);
    LCD_WR_DATA(0x09);
    LCD_WR_DATA(0x00);
    LCD_WR_REG(0XE1);      // Set Gamma
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x1C);
    LCD_WR_DATA(0x20);
    LCD_WR_DATA(0x04);
    LCD_WR_DATA(0x10);
    LCD_WR_DATA(0x08);
    LCD_WR_DATA(0x34);
    LCD_WR_DATA(0x47);
    LCD_WR_DATA(0x44);
    LCD_WR_DATA(0x05);
    LCD_WR_DATA(0x0B);
    LCD_WR_DATA(0x09);
    LCD_WR_DATA(0x2F);
    LCD_WR_DATA(0x36);
    LCD_WR_DATA(0x0F);
    LCD_WR_REG(0x2B);
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x01);
    LCD_WR_DATA(0x3f);
    LCD_WR_REG(0x2A);
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x00);
    LCD_WR_DATA(0xef);
    LCD_WR_REG(0x11);     // Exit Sleep
    sleep_ms(120); // Wait 120 ms
    LCD_WR_REG(0x29);     // Display on

    LCD_direction(USE_HORIZONTAL);
    lcddev.select(0);
}

void LCD_Setup() {
    tft_select(0);
    tft_reset(0);
    tft_reg_select(0);
    LCD_Init(tft_reset, tft_select, tft_reg_select);
}

//===========================================================================
// Select a subset of the display to work on, and issue the "Write RAM"
// command to prepare to send pixel data to it.
//===========================================================================
void LCD_SetWindow(uint16_t xStart, uint16_t yStart, uint16_t xEnd, uint16_t yEnd)
{
    LCD_WR_REG(lcddev.setxcmd);
    LCD_WR_DATA(xStart>>8);
    LCD_WR_DATA(0x00FF&xStart);
    LCD_WR_DATA(xEnd>>8);
    LCD_WR_DATA(0x00FF&xEnd);

    LCD_WR_REG(lcddev.setycmd);
    LCD_WR_DATA(yStart>>8);
    LCD_WR_DATA(0x00FF&yStart);
    LCD_WR_DATA(yEnd>>8);
    LCD_WR_DATA(0x00FF&yEnd);

    LCD_WriteRAM_Prepare();
}


void init_dma_lcd() {
    DMA_CH_LCD = dma_claim_unused_channel(true);
    dma_channel_config conf = dma_channel_get_default_config(DMA_CH_LCD); // to configure the channel
    //dma_channel_claim(DMA_CH_LCD);
    dma_channel_set_write_addr(DMA_CH_LCD, &spi0_hw->dr, false); // the write addr the screen
    channel_config_set_transfer_data_size(&conf, DMA_SIZE_8); // two bytes at a time
    //when actually calling dma for spi, make sure to change the spi from 8 bits to
    channel_config_set_read_increment(&conf, true); // increment in the buffer to get every pixel
    channel_config_set_dreq(&conf, DREQ_SPI0_TX); // enable the spi to controll transfer rate
    channel_config_set_write_increment(&conf, false);
    
    dma_channel_set_read_addr(DMA_CH_LCD, RAM_ADDR, false); // the read addr the ram buffer
    dma_channel_set_transfer_count(DMA_CH_LCD, 153600, false);
    dma_channel_set_config(DMA_CH_LCD, &conf, false); // sets the configuration above
}

void display_image(const uint8_t *buffer){
    
    lcddev.select(1);
    LCD_SetWindow(0, 0, lcddev.width - 1, lcddev.height - 1);
    LCD_WriteData16_Prepare();
    dma_channel_set_read_addr(DMA_CH_LCD, buffer, false);
    dma_channel_set_transfer_count(DMA_CH_LCD, 153600, false);
    dma_channel_start(DMA_CH_LCD);
    dma_channel_wait_for_finish_blocking(DMA_CH_LCD);
    LCD_WriteData16_End();
    lcddev.select(0);

}