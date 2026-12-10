// SPDX-License-Identifier: MIT
// LILYGO T5 E-Paper S3 Pro Lite hardware. Pins come from the board's schematic
// (T5 E-paper S3 Pro V1.0 24-12-24) as listed in Xinyuan-LilyGO/T5S3-4.7-e-paper-PRO
// docs/pinmap.md; NOTICE.md has the commit.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BOARD_NAME "T5S3 Pro Lite"

// BL_EN drives the EN pin of the PT4103B23F LED boost driver for the warm front light.
// PWM sets the brightness; pinmap.md asks for at most about 1 kHz.
#define PIN_FRONT_LIGHT 11
#define FRONT_LIGHT_PWM_HZ 1000
#define FRONT_LIGHT_PWM_BITS 12
#define FRONT_LIGHT_MAX_DUTY ((1u << FRONT_LIGHT_PWM_BITS) - 1)

// BOOT, on the left side. Low while pressed. The second side key (S3) is on the PCA9535
// expander (IO1_2, active low) on the shared I2C bus (GPIO39/40).
#define PIN_BOOT 0
#define PIN_I2C_SDA 39
#define PIN_I2C_SCL 40
#define I2C_ADDR_PCA9535 0x20
#define I2C_ADDR_BQ25896 0x6B

// ED047TC1 on epdiy's lilygo_board_s3 (TPS651851 + PCA9535 on I2C GPIO39/40).
// VCOM and pixel clock as in LILYGO's factory firmware.
#define EPD_VCOM_MV 1560
#define EPD_PIXEL_CLOCK_MHZ 17

// Front light off, BOOT as an input, then the e-paper (cleared to white) and the LVGL
// display driver. Call first so the light stays dark during start-up.
void led_board_init(void);
// Runs LVGL and the e-paper refresh from their own tasks. Call after the screen is built.
void led_board_start_lvgl(void);
void led_board_front_light_write(uint32_t duty);
bool led_board_boot_pressed(void);
bool led_board_side_button_pressed(void);
bool led_board_usb_connected(void);
// Turns off the front light, clears the e-paper, and puts the BQ25896 into ship mode
// (BATFET_DIS=1). On battery, power cuts immediately (wake with the S4 power key or USB);
// while USB is connected, enters deep sleep until unplugged or woken by BOOT/RST.
void led_board_power_off(void);
