/* Waveshare ESP32-S3-ETH (and -POE-ETH) pins, from Waveshare's schematic
 * (ESP32S3-ETH.SchDoc, 2024-12-21) and wiki. GPL-3.0-or-later.
 *
 * Headers (Pico-style), pin: signal
 *   H1:  1 VBUS (5 V, same net as the PoE 5 V and the USB-C VBUS)
 *        2 VSYS   3 GND   4 3V3_EN   5 3V3   6 GPIO21 (RGB LED data)
 *        7 GPIO17 8 GND   9 GPIO16  10 GPIO18  11 CHIP_PU (EN)  12 GPIO15
 *       13 GND   14 GPIO3 15 GPIO2  16 GPIO1  17 GPIO0 (BOOT)   18 GND
 *       19 GPIO44 (U0RXD) 20 GPIO43 (U0TXD)
 *   H2:  1 GPIO20 (USB D+)  2 GPIO19 (USB D-)  3 GND  4 GPIO48  5 GPIO47
 *        6 GPIO46  7 GPIO45  8 GND  9 GPIO42 10 GPIO41 11 GPIO40 12 GPIO39
 *       13 GND 14 GPIO38 15 GPIO37 16 GPIO36 17 GPIO35 18 GND 19 GPIO34 20 GPIO33
 * GPIO33-37 belong to the octal PSRAM; GPIO0, 3, 45 and 46 are strapping
 * pins; GPIO1-3, 15, 18, 38-42, 45-48 also go to the camera connector. */
#pragma once
#include "sdkconfig.h"

#if CONFIG_IDF_TARGET_ESP32P4
/* Waveshare ESP32-P4-ETH, from its schematic (ESP32-P4-ETH-datasheet.pdf).
 * IP101 on the chip's MAC: RMII on the ESP-IDF default pins (28-31, 34, 35,
 * 49, 50, 52; 50 MHz from the PHY on GPIO50).
 * J3: 1 VCC_5V  2 D-  3 D+  4 GND (USB OTG HS, the port for the C5).
 * USB-C: CH343P on UART0 (37/38). Its DTR/RTS circuit and BOOT are on GPIO35,
 * which is also RMII TXD1: never configure it, and hold DTR = RTS.
 * P1 (Pico-style): 31 GPIO23, 32 GPIO22, 33 GND, 39 VCC_5V. */
#define ETH_PHY_ADDR 1
#define ETH_RST 51

/* UART to the C5 (LINK UART): P1-32 and P1-31, next to GND at P1-33. */
#define C5_UART_TX_DEFAULT 22
#define C5_UART_RX_DEFAULT 23
#define C5_UART_BAUD_DEFAULT 921600

/* Status LED (external, active high, with a resistor): P1-29, GND at P1-28. */
#define LED_GPIO 26
#define LED_WS2812 0

/* Speaker (SPK, H6): ES8311 codec (I2C 0x30, I2S) and NS4150B amplifier. */
#define HAVE_SPEAKER 1
#define AUDIO_I2C_SDA 7
#define AUDIO_I2C_SCL 8
#define AUDIO_I2S_MCLK 13
#define AUDIO_I2S_BCLK 12
#define AUDIO_I2S_WS 10
#define AUDIO_I2S_DOUT 9 /* to the codec's DSDIN; ASDOUT (11) is unused */
#define AUDIO_PA_EN 53

/* Header pins the UART may use: free GPIOs of P1 (not I2C, USB or the LED). */
#define UART_PIN_MASK (0x7CULL | 0xFFC000ULL | (1ULL << 27) | (1ULL << 32) | (1ULL << 33) |                        (1ULL << 46) | (1ULL << 47) | (1ULL << 48) | (1ULL << 54))

/* The configuration console is UART0 (USB-C), in both link modes. */
#define CONSOLE_ON_UART 1

#else /* ESP32-S3-ETH */

/* W5500 on SPI2. */
#define ETH_SPI_HOST SPI2_HOST
#define ETH_SPI_MISO 12
#define ETH_SPI_MOSI 11
#define ETH_SPI_SCLK 13
#define ETH_SPI_CS 14
#define ETH_INT 10
#define ETH_RST 9
#define ETH_SPI_MHZ 20

/* UART to the C5 (LINK UART): H1-7 and H1-9, with GND at H1-8 between them. */
#define C5_UART_TX_DEFAULT 17
#define C5_UART_RX_DEFAULT 16
#define C5_UART_BAUD_DEFAULT 921600

/* Status LED: the board's RGB LED. */
#define LED_GPIO 21
#define LED_WS2812 1

#define BOOT_BUTTON 0
#define HAVE_SPEAKER 0
#define CONSOLE_ON_UART 0

#endif
