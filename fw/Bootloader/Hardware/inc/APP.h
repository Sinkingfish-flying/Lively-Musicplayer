#ifndef __APP_H
#define __APP_H

#include "main.h"
void SysTick_Init_1ms(void);
uint16_t Calc_CRC16(const uint8_t *buf, uint16_t len);
void Boot_SendAck(uint8_t cmd, uint8_t status);
void Boot_JumpToApp(uint32_t app_addr);
void Boot_ProcessFrame(uint8_t *buf, uint16_t total_len);
void UI_PlayBootAnim(void);
void UI_PlayUpgradeAnim(void);
void UI_ShowEraseState(uint32_t fw_size);
#endif
