#include "hardware/gpio.h"

#include "board_config.h"
#include "mcp4922.h"

#define MCP4922_COMMAND_BASE 0x3000u
#define MCP4922_CHANNEL_B_BIT 0x8000u
#define MCP4922_MAX_VALUE 4095u

void mcp4922_init(void)
{
    gpio_init(DAC_CS_PIN);
    gpio_put(DAC_CS_PIN, 1);
    gpio_set_dir(DAC_CS_PIN, GPIO_OUT);

    gpio_set_function(DAC_SPI_SCK_PIN, GPIO_FUNC_SPI);
    gpio_set_function(DAC_SPI_MOSI_PIN, GPIO_FUNC_SPI);

    spi_init(DAC_SPI_INSTANCE, DAC_SPI_BAUD);
    spi_set_format(DAC_SPI_INSTANCE, 8, SPI_CPOL_0, SPI_CPHA_0,
                   SPI_MSB_FIRST);
}

void mcp4922_write(mcp4922_channel_t channel, uint16_t value)
{
    uint16_t command;
    uint8_t data[2];

    if (channel != MCP4922_CHANNEL_A && channel != MCP4922_CHANNEL_B) {
        return;
    }

    if (value > MCP4922_MAX_VALUE) {
        value = MCP4922_MAX_VALUE;
    }

    command = MCP4922_COMMAND_BASE | value;
    if (channel == MCP4922_CHANNEL_B) {
        command |= MCP4922_CHANNEL_B_BIT;
    }

    data[0] = (uint8_t)(command >> 8);
    data[1] = (uint8_t)command;

    gpio_put(DAC_CS_PIN, 0);
    spi_write_blocking(DAC_SPI_INSTANCE, data, 2);
    gpio_put(DAC_CS_PIN, 1);
}
