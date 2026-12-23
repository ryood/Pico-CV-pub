#pragma once

#include <stdint.h>

typedef enum {
    MCP4922_CHANNEL_A = 0,
    MCP4922_CHANNEL_B = 1,
} mcp4922_channel_t;

void mcp4922_init(void);
void mcp4922_write(mcp4922_channel_t channel, uint16_t value);
