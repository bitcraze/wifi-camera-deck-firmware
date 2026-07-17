#pragma once

#include <stddef.h>
#include <stdint.h>

#define UARTLINK_CRC16_INITIAL 0xFFFFu

uint16_t uartlink_begin_crc16(void);
uint16_t uartlink_update_crc16(uint16_t crc, const uint8_t *data, size_t length);
uint16_t uartlink_calculate_crc16(const uint8_t *data, size_t length);
