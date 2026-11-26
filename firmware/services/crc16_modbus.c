/**
 * @file    crc16_modbus.c
 * @brief   CRC-16/MODBUS 实现（逐位，查表版在 Flash 紧张时再评估）。
 */
#include "crc16_modbus.h"

uint16_t crc16_modbus_init(void)
{
    return 0xFFFFu;
}

uint16_t crc16_modbus_update(uint16_t crc, const uint8_t *data, uint16_t len)
{
    uint16_t i;
    uint8_t bit;

    if (data == 0) {
        return crc;
    }

    for (i = 0u; i < len; ++i) {
        crc ^= (uint16_t)data[i];
        for (bit = 0u; bit < 8u; ++bit) {
            if ((crc & 1u) != 0u) {
                crc = (uint16_t)((crc >> 1) ^ 0xA001u);
            } else {
                crc = (uint16_t)(crc >> 1);
            }
        }
    }

    return crc;
}

uint16_t crc16_modbus(const uint8_t *data, uint16_t len)
{
    return crc16_modbus_update(crc16_modbus_init(), data, len);
}