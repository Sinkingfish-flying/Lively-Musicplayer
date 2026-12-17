#ifndef __OLED_H
#define __OLED_H
#include "stm32f10x.h"                  // Device header

typedef struct {
    const char *label;  // 左侧菜单项名称
    const char *value;  // 右侧当前参数值 (无则传 "")
} OLED_MenuRow_t;

void OLED_ShowPair_Px(uint8_t Line, int16_t x1, const char *s1, int16_t x2, const char *s2);
void OLED_Init(void);
void OLED_Clear(void);
void OLED_ShowChar(uint8_t Line, uint8_t Column, char Char);
void OLED_ShowString(uint8_t Line, uint8_t Column, char *String);
void OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
void OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length);
void OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
void OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length);
void OLED_ShowPair_Px(uint8_t Line, int16_t x1, const char *s1, int16_t x2, const char *s2);
void OLED_DrawVolumeWidget(uint8_t Line, uint8_t fill_px, uint8_t vol_num, int16_t slide_x);
uint16_t OLED_StrPixelWidth(const char *s);
void OLED_RenderSmoothMenu(const OLED_MenuRow_t *rows, uint8_t count,
                           int16_t scroll_y, int16_t slide_x,
                           int16_t box_x, int16_t box_y, int16_t box_w,
                           int16_t sb_y, uint8_t sb_h);
#endif
