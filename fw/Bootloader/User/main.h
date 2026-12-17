#ifndef __MAIN_H
#define __MAIN_H

#include "stm32f10x.h"                  // Device header
#include "Serial.h"
#include <stdint.h>
#include "APP.h"
#include "MAX7219.h"
#include "OLED.h"


#define APP_START_ADDR      0x08004000  // App 起始地址 (16KB 偏移)
#define APP_MAX_SIZE        0x0000C000  // App 最大 48KB
#define FLASH_PAGE_SIZE     1024        // C8T6 每页 1KB
#define PACKET_SIZE         256         // 每包固件数据固定 256 字节

#define DEV_ADDR            0x01        // 本机设备地址
#define FRAME_HEAD_0        0xAA
#define FRAME_HEAD_1        0x55
#define FRAME_TAIL_0        0x0D
#define FRAME_TAIL_1        0x0A
#define RX_BUF_MAX          300         // 足够装下 256B 数据 + 2B 序号 + 10B 帧开销

#define BOOT_WAIT_MS        5000        // 上电等待升级指令的超时时间 (2秒)

#endif
