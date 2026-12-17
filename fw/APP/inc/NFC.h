#ifndef __NFC_H
#define __NFC_H

// 引脚宏定义
#define RC522_CS_PIN      GPIO_Pin_12
#define RC522_RST_PIN     GPIO_Pin_11
#define RC522_GPIO_PORT   GPIOB

// 片选与复位操作
#define RC522_CS_Enable()   GPIO_ResetBits(RC522_GPIO_PORT, RC522_CS_PIN)
#define RC522_CS_Disable()  GPIO_SetBits(RC522_GPIO_PORT, RC522_CS_PIN)
#define RC522_RST_High()    GPIO_SetBits(RC522_GPIO_PORT, RC522_RST_PIN)
#define RC522_RST_Low()     GPIO_ResetBits(RC522_GPIO_PORT, RC522_RST_PIN)

#include "main.h"
void RC522_SPI_Init(void);
uint8_t RC522_SPI_ReadWriteByte(uint8_t TxData);
uint8_t RC522_ReadVersion(void);


#endif
