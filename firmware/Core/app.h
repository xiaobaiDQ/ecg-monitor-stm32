/**
 * @file    app.h
 * @brief   主程序对外钩子：中断入口与初始化入口。
 */
#ifndef APP_H
#define APP_H

/** AD8232 采样中断中调用（ADC1 EOC）：换算并写入采样环。
 *  当前 Keil 工程由 Hardware/AD8232.c 直接入环，本钩子供 HAL 骨架复用。 */
void ecg_app_on_sample_isr(void);

#endif /* APP_H */