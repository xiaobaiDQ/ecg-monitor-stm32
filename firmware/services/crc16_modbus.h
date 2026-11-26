/**
 * @file    crc16_modbus.h
 * @brief   CRC-16/MODBUS（多项式 0xA001 反射形式，初值 0xFFFF，不取反）。
 *
 * 覆盖范围与字节序由调用方决定：本模块只对给定字节序列计算 CRC，
 * 协议层再把结果按小端追加到帧尾（V2 第 7.2 节）。
 */
#ifndef CRC16_MODBUS_H
#define CRC16_MODBUS_H

#include <stdint.h>

/** 计算 data[0..len-1] 的 CRC-16/MODBUS；允许 len==0（返回初值 0xFFFF）。 */
uint16_t crc16_modbus(const uint8_t *data, uint16_t len);

/** 分段累加：以 crc16_modbus_init() 的返回值作为 crc 传入。 */
uint16_t crc16_modbus_init(void);
uint16_t crc16_modbus_update(uint16_t crc, const uint8_t *data, uint16_t len);

#endif /* CRC16_MODBUS_H */