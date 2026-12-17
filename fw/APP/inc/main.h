#ifndef __MAIN_H
#define __MAIN_H

/*头文件引用*/
#include "stm32f10x.h"                  // Device header
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <stdio.h>
#include "LED.h"
#include "Serial.h"
#include "Audio.h"
#include "MAX7219.h"
#include "RC522.h"
#include "NFC.h"
#include "VL53L0X.h"
#include "Encoder.h"
#include "OLED.h"
#include "APP.h"

// 为旧版固件库桥接新版 CMSIS 的内联宏
#ifndef __STATIC_INLINE
#define __STATIC_INLINE static __inline
#endif
// 桥接内核汇编指令声明：消除隐式声明警告
#if defined(__CC_ARM) // 仅在使用 Keil ARMCC 编译器时生效
    extern uint32_t __CLZ(uint32_t);
    extern int32_t __SSAT(int32_t val, uint32_t sat);
#endif
#include "arm_math.h"

/*全局宏定义*/
#define FFT_LENGTH 64
#define HOST_DEV_ADDR     0x01
#define HOST_RX_BUF_SIZE  64
#define VOL_BAR_MAX_PX  72
#define MENU_ITEM_COUNT 7

#endif
