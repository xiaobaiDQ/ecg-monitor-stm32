/**
 * @file    app.h
 * @brief   主程序对外钩子：中断入口与初始化入口。
 */
#ifndef APP_H
#define APP_H

/** DRDY 下降沿中断中调用：读 9 字节并写入采样环（V2 第 5.5 节）。 */
void ecg_app_on_drdy_isr(void);

#endif /* APP_H */