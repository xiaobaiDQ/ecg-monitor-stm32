/**
 * @file    test_crc16.c
 * @brief   CRC-16/MODBUS 标准向量与分段累加测试。
 */
#include "test_util.h"
#include "crc16_modbus.h"

void test_crc16_run(void)
{
    /* CRC-16/MODBUS 公认校验向量："123456789" -> 0x4B37 */
    static const uint8_t check[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };

    TEST_ASSERT_EQ_U16(0x4B37u, crc16_modbus(check, (uint16_t)sizeof(check)));
    TEST_ASSERT_EQ_U16(0xFFFFu, crc16_modbus(0, 0u));

    /* 分段累加必须等价于一次计算 */
    TEST_ASSERT_EQ_U16(crc16_modbus(check, (uint16_t)sizeof(check)),
                       crc16_modbus_update(crc16_modbus_update(crc16_modbus_init(),
                                                               check, 4u),
                                           &check[4], (uint16_t)(sizeof(check) - 4u)));

    /* V2 第 7.2 节两条官方帧：CRC 覆盖 ver_type..payload 尾，追加为小端 */
    {
        static const uint8_t wave_payload[] = {
            0x11, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00,
            0xD0, 0x02, 0x02, 0xE8, 0x03, 0x00
        };
        static const uint8_t status_payload[] = {
            0x12, 0x05, 0x00, 0x34, 0x12, 0x00, 0x00,
            0xD0, 0x02, 0x03
        };

        TEST_ASSERT_EQ_U16(0xE92Du, crc16_modbus(wave_payload,
                                                 (uint16_t)sizeof(wave_payload)));
        TEST_ASSERT_EQ_U16(0x21D9u, crc16_modbus(status_payload,
                                                 (uint16_t)sizeof(status_payload)));
    }
}