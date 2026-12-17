#ifndef __MAX7219_H
#define __MAX7219_H

#include "main.h"
void MAX7219_Init(void);
void MAX7219_DrawColumn_WithPeak(uint8_t x, uint8_t bar_h, uint8_t peak_h);
void MAX7219_Refresh(void);
void MAX7219_SetCol(uint8_t col, uint8_t data);
void MAX7219_ClearCanvas(void);
void MAX7219_DrawPixel(int8_t x, int8_t y, uint8_t on);
void MAX7219_SetBrightness(uint8_t level);

#endif
