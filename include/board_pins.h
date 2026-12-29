#pragma once
// Hardware pin map for the LilyGo T-Embed CC1101 (T_Embed_PN532 board files).

// System
#define BOARD_USER_KEY 6
#define BOARD_PWR_EN 15

// Display (ST7789, 170x320 native, landscape at rotation 3)
#define DISPLAY_WIDTH 170
#define DISPLAY_HEIGHT 320
#define DISPLAY_BL 21
#define DISPLAY_CS 41
#define DISPLAY_MISO 10
#define DISPLAY_MOSI 9
#define DISPLAY_SCLK 11
#define DISPLAY_DC 16
#define DISPLAY_RST -1

// Rotary encoder (button is the BOOT pin, active low)
#define ENCODER_INA 4
#define ENCODER_INB 5
#define ENCODER_KEY 0

// I2C bus (PN532 NFC reader, battery charger and fuel gauge)
#define BOARD_I2C_SDA 8
#define BOARD_I2C_SCL 18
#define BOARD_PN532_IRQ 17
#define BOARD_PN532_RST 45

// Shared HSPI bus (display, SD card, CC1101)
#define BOARD_SPI_SCK 11
#define BOARD_SPI_MOSI 9
#define BOARD_SPI_MISO 10

// MicroSD card
#define BOARD_SD_CS 13

// Onboard CC1101 Sub-GHz radio
#define BOARD_CC1101_CS 12
#define BOARD_CC1101_GDO0 3
#define BOARD_CC1101_GDO2 38
#define BOARD_CC1101_SW1 47
#define BOARD_CC1101_SW0 48
