/*---------------------------------------------------------------------------/
/  FatFs - FAT file system module configuration file  R0.11 (C)ChaN, 2015
/---------------------------------------------------------------------------/
/  T-015 项目配置：STM32F103C8T6，64 KB Flash / 20 KB SRAM，单卷、FAT32、
/  仅 8.3 文件名，关闭 LFN / 格式化 / 字符串函数以控制体积。
/  原始模板见器件包 ffconf_template.h；本文件未改 FatFs 源码。
/---------------------------------------------------------------------------*/

#ifndef _FFCONF
#define _FFCONF 32020   /* Revision ID，必须与 ff.h 的 _FATFS 一致 */

/*---------------------------------------------------------------------------/
/ Functions and Buffer Configurations
/---------------------------------------------------------------------------*/

#define _FS_TINY                1   /* 1: 文件对象共用 FATFS 的扇区缓冲，省 RAM */
#define _FS_READONLY            0   /* 0: 读/写（需要 f_write / f_sync） */
#define _FS_MINIMIZE            0   /* 0: 保留 f_stat / f_unlink 等基本 API */
#define _USE_STRFUNC            0   /* 0: 不用 f_printf 等字符串函数 */
#define _USE_FIND               0
#define _USE_MKFS               0   /* 0: 固件不格式化卡，卡须预格式化为 FAT32 */
#define _USE_FASTSEEK           0
#define _USE_LABEL              0
#define _USE_FORWARD            0
#define _USE_BUFF_WO_ALIGNMENT  1   /* 无 DMA，允许非 32 位对齐缓冲 */

/*---------------------------------------------------------------------------/
/ Locale and Namespace Configurations
/---------------------------------------------------------------------------*/

#define _CODE_PAGE              437 /* 文件名只用 ASCII（ECG0001.ECG） */
#define _USE_LFN                0   /* 0: 关闭长文件名，省 Flash/RAM */
#define _MAX_LFN                12
#define _LFN_UNICODE            0
#define _STRF_ENCODE            0
#define _FS_RPATH               0

/*---------------------------------------------------------------------------/
/ Drive/Volume Configurations
/---------------------------------------------------------------------------*/

#define _VOLUMES                1
#define _STR_VOLUME_ID          0
#define _VOLUME_STRS            "SD"
#define _MULTI_PARTITION        0
#define _MIN_SS                 512
#define _MAX_SS                 512
#define _USE_TRIM               0
#define _FS_NOFSINFO            0

/*---------------------------------------------------------------------------/
/ System Configurations
/---------------------------------------------------------------------------*/

#define _FS_NORTC               1   /* 无 RTC：使用固定时间戳 */
#define _NORTC_MON              1
#define _NORTC_MDAY             1
#define _NORTC_YEAR             2026
#define _FS_LOCK                0
#define _FS_REENTRANT           0
#define _FS_TIMEOUT             1000
#define _WORD_ACCESS            0   /* Cortex-M3 按字节访问，兼容未对齐 */

#endif /* _FFCONF */