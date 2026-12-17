#ifndef __RC522_H
#define __RC522_H

#include "stm32f10x.h"

// 状态码
#define MI_OK                 0
#define MI_NOTAGERR           1
#define MI_ERR                2

// RC522 命令字
#define PCD_IDLE              0x00               // 取消当前命令
#define PCD_TRANSCEIVE        0x0C               // 发送并接收数据
#define PCD_RESETPHASE        0x0F               // 软复位

// PICC(卡片) 命令字
#define PICC_REQIDL           0x26               // 寻天线区内未进入休眠状态的卡
#define PICC_ANTICOLL         0x93               // 防冲突

// RC522 核心寄存器地址
#define CommandReg            0x01
#define ComIrqReg             0x04
#define DivIrqReg             0x05
#define ErrorReg              0x06
#define Status2Reg            0x08
#define FIFODataReg           0x09
#define FIFOLevelReg          0x0A
#define ControlReg            0x0C
#define BitFramingReg         0x0D
#define CollReg               0x0E
#define ModeReg               0x11
#define TxControlReg          0x14
#define TxAutoReg             0x15
#define TModeReg              0x2A
#define TPrescalerReg         0x2B
#define TReloadRegH           0x2C
#define TReloadRegL           0x2D
#define ComIEnReg             0x02    					// 使能中断请求寄存器

extern void RC522_SPI_Init(void); 
void PcdReset(void);
void PcdAntennaOn(void);
char PcdRequest(uint8_t reqMode, uint8_t *TagType);
char PcdAnticoll(uint8_t *snr);

#endif
