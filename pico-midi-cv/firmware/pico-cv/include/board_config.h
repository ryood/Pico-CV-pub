/* Proto-Aの信号割り当てと通信設定。 */
#pragma once

#include "hardware/spi.h"
#include "hardware/uart.h"

#define MIDI_UART_INSTANCE uart0
#define MIDI_UART_RX_PIN 1
#define MIDI_UART_BAUD 31250

#define GATE_OUTPUT_PIN 20

#define GLIDE_POT_ADC_PIN 26
#define GLIDE_POT_ADC_CHANNEL 0
#define AUX_POT_ADC_PIN 27
#define AUX_POT_ADC_CHANNEL 1
#define UI_SW_AUX_PIN 6

#define DAC_SPI_INSTANCE spi0
#define DAC_SPI_SCK_PIN 18
#define DAC_SPI_MOSI_PIN 19
#define DAC_CS_PIN 17
#define DAC_SPI_BAUD 1000000

/* 番号はGPIO番号。物理ピン番号ではない。 */
#define UI_ENCODER_A_PIN 2
#define UI_ENCODER_B_PIN 3
#define UI_ENTER_PIN 4
#define UI_BACK_PIN 5
#define UI_SW_A_PIN 7
#define UI_SW_B_PIN 8
#define UI_LED_A_PIN 9
#define UI_I2C_INSTANCE i2c1
#define UI_I2C_SDA_PIN 10
#define UI_I2C_SCL_PIN 11
#define UI_I2C_BAUD 400000
