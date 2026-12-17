#include "stm32f10x.h"
#include "OLED_Font.h"
#include "OLED.h"

/*引脚配置*/
#define OLED_W_SCL(x)		GPIO_WriteBit(GPIOB, GPIO_Pin_8, (BitAction)(x))
#define OLED_W_SDA(x)		GPIO_WriteBit(GPIOB, GPIO_Pin_9, (BitAction)(x))

/*引脚初始化*/
void OLED_I2C_Init(void)
{
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
	
	GPIO_InitTypeDef GPIO_InitStructure;
 	GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_OD;
	GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_8;
 	GPIO_Init(GPIOB, &GPIO_InitStructure);
	GPIO_InitStructure.GPIO_Pin = GPIO_Pin_9;
 	GPIO_Init(GPIOB, &GPIO_InitStructure);
	
	OLED_W_SCL(1);
	OLED_W_SDA(1);
}

/**
  * @brief  I2C开始
  * @param  无
  * @retval 无
  */
void OLED_I2C_Start(void)
{
	OLED_W_SDA(1);
	OLED_W_SCL(1);
	OLED_W_SDA(0);
	OLED_W_SCL(0);
}

/**
  * @brief  I2C停止
  * @param  无
  * @retval 无
  */
void OLED_I2C_Stop(void)
{
	OLED_W_SDA(0);
	OLED_W_SCL(1);
	OLED_W_SDA(1);
}

/**
  * @brief  I2C发送一个字节
  * @param  Byte 要发送的一个字节
  * @retval 无
  */
void OLED_I2C_SendByte(uint8_t Byte)
{
	uint8_t i;
	for (i = 0; i < 8; i++)
	{
		OLED_W_SDA(!!(Byte & (0x80 >> i)));
		OLED_W_SCL(1);
		OLED_W_SCL(0);
	}
	OLED_W_SCL(1);	//额外的一个时钟，不处理应答信号
	OLED_W_SCL(0);
}

/**
  * @brief  OLED写命令
  * @param  Command 要写入的命令
  * @retval 无
  */
void OLED_WriteCommand(uint8_t Command)
{
	OLED_I2C_Start();
	OLED_I2C_SendByte(0x78);		//从机地址
	OLED_I2C_SendByte(0x00);		//写命令
	OLED_I2C_SendByte(Command); 
	OLED_I2C_Stop();
}

/**
  * @brief  OLED写数据
  * @param  Data 要写入的数据
  * @retval 无
  */
void OLED_WriteData(uint8_t Data)
{
	OLED_I2C_Start();
	OLED_I2C_SendByte(0x78);		//从机地址
	OLED_I2C_SendByte(0x40);		//写数据
	OLED_I2C_SendByte(Data);
	OLED_I2C_Stop();
}

/**
  * @brief  OLED设置光标位置
  * @param  Y 以左上角为原点，向下方向的坐标，范围：0~7
  * @param  X 以左上角为原点，向右方向的坐标，范围：0~127
  * @retval 无
  */
void OLED_SetCursor(uint8_t Y, uint8_t X)
{
	OLED_WriteCommand(0xB0 | Y);					//设置Y位置
	OLED_WriteCommand(0x10 | ((X & 0xF0) >> 4));	//设置X位置高4位
	OLED_WriteCommand(0x00 | (X & 0x0F));			//设置X位置低4位
}

/**
  * @brief  OLED清屏
  * @param  无
  * @retval 无
  */
void OLED_Clear(void)
{  
	uint8_t i, j;
	for (j = 0; j < 8; j++)
	{
		OLED_SetCursor(j, 0);
		for(i = 0; i < 128; i++)
		{
			OLED_WriteData(0x00);
		}
	}
}

/**
  * @brief  OLED显示一个字符
  * @param  Line 行位置，范围：1~4
  * @param  Column 列位置，范围：1~16
  * @param  Char 要显示的一个字符，范围：ASCII可见字符
  * @retval 无
  */
void OLED_ShowChar(uint8_t Line, uint8_t Column, char Char)
{      	
	uint8_t i;
	OLED_SetCursor((Line - 1) * 2, (Column - 1) * 8);		//设置光标位置在上半部分
	for (i = 0; i < 8; i++)
	{
		OLED_WriteData(OLED_F8x16[Char - ' '][i]);			//显示上半部分内容
	}
	OLED_SetCursor((Line - 1) * 2 + 1, (Column - 1) * 8);	//设置光标位置在下半部分
	for (i = 0; i < 8; i++)
	{
		OLED_WriteData(OLED_F8x16[Char - ' '][i + 8]);		//显示下半部分内容
	}
}

/**
  * @brief  OLED显示字符串
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  String 要显示的字符串，范围：ASCII可见字符
  * @retval 无
  */
void OLED_ShowString(uint8_t Line, uint8_t Column, char *String)
{
	uint8_t i;
	for (i = 0; String[i] != '\0'; i++)
	{
		OLED_ShowChar(Line, Column + i, String[i]);
	}
}

/**
  * @brief  OLED次方函数
  * @retval 返回值等于X的Y次方
  */
uint32_t OLED_Pow(uint32_t X, uint32_t Y)
{
	uint32_t Result = 1;
	while (Y--)
	{
		Result *= X;
	}
	return Result;
}

/**
  * @brief  OLED显示数字（十进制，正数）
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  Number 要显示的数字，范围：0~4294967295
  * @param  Length 要显示数字的长度，范围：1~10
  * @retval 无
  */
void OLED_ShowNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i;
	for (i = 0; i < Length; i++)							
	{
		OLED_ShowChar(Line, Column + i, Number / OLED_Pow(10, Length - i - 1) % 10 + '0');
	}
}

/**
  * @brief  OLED显示数字（十进制，带符号数）
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  Number 要显示的数字，范围：-2147483648~2147483647
  * @param  Length 要显示数字的长度，范围：1~10
  * @retval 无
  */
void OLED_ShowSignedNum(uint8_t Line, uint8_t Column, int32_t Number, uint8_t Length)
{
	uint8_t i;
	uint32_t Number1;
	if (Number >= 0)
	{
		OLED_ShowChar(Line, Column, '+');
		Number1 = Number;
	}
	else
	{
		OLED_ShowChar(Line, Column, '-');
		Number1 = -Number;
	}
	for (i = 0; i < Length; i++)							
	{
		OLED_ShowChar(Line, Column + i + 1, Number1 / OLED_Pow(10, Length - i - 1) % 10 + '0');
	}
}

/**
  * @brief  OLED显示数字（十六进制，正数）
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  Number 要显示的数字，范围：0~0xFFFFFFFF
  * @param  Length 要显示数字的长度，范围：1~8
  * @retval 无
  */
void OLED_ShowHexNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i, SingleNumber;
	for (i = 0; i < Length; i++)							
	{
		SingleNumber = Number / OLED_Pow(16, Length - i - 1) % 16;
		if (SingleNumber < 10)
		{
			OLED_ShowChar(Line, Column + i, SingleNumber + '0');
		}
		else
		{
			OLED_ShowChar(Line, Column + i, SingleNumber - 10 + 'A');
		}
	}
}

/**
  * @brief  OLED显示数字（二进制，正数）
  * @param  Line 起始行位置，范围：1~4
  * @param  Column 起始列位置，范围：1~16
  * @param  Number 要显示的数字，范围：0~1111 1111 1111 1111
  * @param  Length 要显示数字的长度，范围：1~16
  * @retval 无
  */
void OLED_ShowBinNum(uint8_t Line, uint8_t Column, uint32_t Number, uint8_t Length)
{
	uint8_t i;
	for (i = 0; i < Length; i++)							
	{
		OLED_ShowChar(Line, Column + i, Number / OLED_Pow(2, Length - i - 1) % 2 + '0');
	}
}

/**
  * @brief  在指定行绘制 [动态小喇叭图标] + [72px 圆角胶囊进度条] + [音量数字]
  * @param  Line     行号 (1~4)
  * @param  fill_px  胶囊内部填充像素数 (0 ~ 72)
  * @param  vol_num  当前显示的音量数值 (0 ~ 30)
  */
void OLED_DrawVolumeWidget(uint8_t Line, uint8_t fill_px, uint8_t vol_num, int16_t slide_x)
{
    if (fill_px > 72) fill_px = 72;
    if (vol_num > 30) vol_num = 30;

    uint8_t icon_lv = (vol_num == 0) ? 0 : (vol_num <= 10) ? 1 : (vol_num <= 20) ? 2 : 3;
    uint8_t ch_tens = (vol_num >= 10) ? ('0' + (vol_num / 10)) : ' ';
    uint8_t ch_ones = '0' + (vol_num % 10);

    for (uint8_t page = 0; page < 2; page++)
    {
        OLED_SetCursor((Line - 1) * 2 + page, 0);
        for (int16_t col = 0; col < 128; col++)
        {
            int16_t vx = col - slide_x;
            uint8_t d  = 0x00;

            if (vx >= 4 && vx <= 19)
            {
                d = OLED_SPEAKER_ICON[icon_lv][(vx - 4) + page * 16];
            }
            else if (vx == 25 || vx == 102)
            {
                d = (page == 0) ? 0xF0 : 0x0F;
            }
            else if (vx == 26 || vx == 101)
            {
                d = (page == 0) ? 0x08 : 0x10;
            }
            else if (vx == 27 || vx == 100)
            {
                d = (page == 0) ? 0x04 : 0x20;
            }
            else if (vx >= 28 && vx <= 99)
            {
                d = (page == 0) ? 0x04 : 0x20;
                uint8_t idx = (uint8_t)(vx - 28);
                if (idx < fill_px)
                {
                    if (idx == 0 || idx == fill_px - 1)
                        d |= (page == 0) ? 0xE0 : 0x07;
                    else
                        d |= (page == 0) ? 0xF0 : 0x0F;
                }
            }
            else if (vx >= 108 && vx <= 115)
            {
                d = OLED_F8x16[ch_tens - ' '][(vx - 108) + page * 8];
            }
            else if (vx >= 116 && vx <= 123)
            {
                d = OLED_F8x16[ch_ones - ' '][(vx - 116) + page * 8];
            }

            OLED_WriteData(d);
        }
    }
}
// 计算竖直区间 [y0, y1] 落在当前页 [page_y, page_y+7] 内的 8 位像素掩码
static uint8_t OLED_PageSpanMask(int16_t page_y, int16_t y0, int16_t y1)
{
    if (y1 < page_y || y0 > page_y + 7) return 0x00;
    uint8_t s = (y0 > page_y)     ? (uint8_t)(y0 - page_y) : 0;
    uint8_t e = (y1 < page_y + 7) ? (uint8_t)(y1 - page_y) : 7;
    return (uint8_t)(((1U << (e - s + 1)) - 1U) << s);
}

// 计算中英混排字符串的实际像素宽度 (ASCII=8px, 汉字索引>=0x80=16px)
uint16_t OLED_StrPixelWidth(const char *s)
{
    uint16_t w = 0;
    while (s && *s)
    {
        w += ((uint8_t)(*s) >= 0x80) ? 16 : 8;
        s++;
    }
    return w;
}

// 获取混排字符串在水平偏移 rel_x 处的 16 位竖列点阵 (bit0在顶, bit15在底)
static uint16_t OLED_GetMixedColGlyph(const char *s, uint16_t rel_x)
{
    while (*s)
    {
        uint8_t c = (uint8_t)(*s);
        if (c >= 0x80)
        {
            if (rel_x < 16)
            {
                uint8_t idx = c - 0x80;
                if (idx < OLED_HZ_COUNT)
								{
										return (uint16_t)OLED_HZ16x16[idx * 2][rel_x]
												 | ((uint16_t)OLED_HZ16x16[idx * 2 + 1][rel_x] << 8);
								}
                return 0;
            }
            rel_x -= 16;
        }
        else
        {
            if (rel_x < 8)
            {
                if (c < ' ' || c > '~') c = ' ';
                return (uint16_t)OLED_F8x16[c - ' '][rel_x]
                     | ((uint16_t)OLED_F8x16[c - ' '][rel_x + 8] << 8);
            }
            rel_x -= 8;
        }
        s++;
    }
    return 0;
}
/**
  * @brief  在指定行按像素级 X 坐标叠加显示 1~2 段 ASCII 字符串（自动清掉整行残影）
  * @param  Line  行号 (1~4)
  * @param  x1    字符串1起始像素 X (-128 ~ 127)
  * @param  s1    字符串1 (不需要时传 NULL)
  * @param  x2    字符串2起始像素 X (-128 ~ 127)
  * @param  s2    字符串2 (不需要时传 NULL)
  */


void OLED_ShowPair_Px(uint8_t Line, int16_t x1, const char *s1, int16_t x2, const char *s2)
{
    int16_t end1 = x1 + (int16_t)OLED_StrPixelWidth(s1);
    int16_t end2 = x2 + (int16_t)OLED_StrPixelWidth(s2);

    for (uint8_t page = 0; page < 2; page++)
    {
        OLED_SetCursor((Line - 1) * 2 + page, 0);
        for (int16_t col = 0; col < 128; col++)
        {
            uint8_t byte_data = 0x00;

            if (s1 && col >= x1 && col < end1)
            {
                uint16_t g = OLED_GetMixedColGlyph(s1, (uint16_t)(col - x1));
                byte_data |= (page == 0) ? (uint8_t)(g & 0xFF) : (uint8_t)(g >> 8);
            }
            if (s2 && col >= x2 && col < end2)
            {
                uint16_t g = OLED_GetMixedColGlyph(s2, (uint16_t)(col - x2));
                byte_data |= (page == 0) ? (uint8_t)(g & 0xFF) : (uint8_t)(g >> 8);
            }

            OLED_WriteData(byte_data);
        }
    }
}

void OLED_RenderSmoothMenu(const OLED_MenuRow_t *rows, uint8_t count,
                           int16_t scroll_y, int16_t slide_x,
                           int16_t box_x, int16_t box_y, int16_t box_w,
                           int16_t sb_y, uint8_t sb_h)
{
    if (scroll_y < 0) scroll_y = 0;

    for (uint8_t page = 0; page < 8; page++)
    {
        int16_t page_y    = (int16_t)page * 8;
        int16_t first_idx = (page_y + scroll_y) >> 4;
        uint8_t vis_cnt   = 0;

        const char *v_lbl[2];
        const char *v_val[2];
        int16_t     v_shift[2];
        int16_t     v_lend[2];
        int16_t     v_vx[2];

        for (uint8_t k = 0; k < 2; k++)
        {
            int16_t idx = first_idx + k;
            if (idx < 0 || idx >= count) continue;

            int16_t shift = idx * 16 - scroll_y - page_y;
            if (shift <= -16 || shift >= 8) continue;

            const char *lbl = rows[idx].label ? rows[idx].label : "";
            const char *val = rows[idx].value ? rows[idx].value : "";

            v_lbl[vis_cnt]   = lbl;
            v_val[vis_cnt]   = val;
            v_shift[vis_cnt] = shift;
            v_lend[vis_cnt]  = 6 + (int16_t)OLED_StrPixelWidth(lbl);   // 左侧起点 x=6
            v_vx[vis_cnt]    = 120 - (int16_t)OLED_StrPixelWidth(val); // 右侧右对齐 x=120
            vis_cnt++;
        }

        // 圆角反色框适配 16px 汉字全高（两端各缩 1px 做圆角）
        uint8_t pill_mid  = OLED_PageSpanMask(page_y, box_y,     box_y + 15);
        uint8_t pill_edge = OLED_PageSpanMask(page_y, box_y + 1, box_y + 14);
        uint8_t sb_thumb  = OLED_PageSpanMask(page_y, sb_y,      sb_y + (int16_t)sb_h - 1);

        OLED_SetCursor(page, 0);
        for (int16_t col = 0; col < 128; col++)
        {
            int16_t vx = col - slide_x;
            if (vx < 0 || vx >= 128)
            {
                OLED_WriteData(0x00);
                continue;
            }

            uint8_t d = 0x00;

            if (vx >= 125)
            {
                d = (vx == 126) ? (0x55 | sb_thumb) : sb_thumb;
            }
            else if (vx < 123)
            {
                for (uint8_t m = 0; m < vis_cnt; m++)
                {
                    uint16_t glyph = 0;
                    if (vx >= 6 && vx < v_lend[m])
                    {
                        glyph = OLED_GetMixedColGlyph(v_lbl[m], (uint16_t)(vx - 6));
                    }
                    else if (vx >= v_vx[m] && vx < 120)
                    {
                        glyph = OLED_GetMixedColGlyph(v_val[m], (uint16_t)(vx - v_vx[m]));
                    }

                    if (glyph != 0)
                    {
                        if (v_shift[m] >= 0) d |= (uint8_t)(glyph << v_shift[m]);
                        else                 d |= (uint8_t)(glyph >> (-v_shift[m]));
                    }
                }

                if (vx >= box_x && vx < box_x + box_w)
                {
                    uint8_t is_edge = (vx == box_x || vx == box_x + box_w - 1);
                    d ^= is_edge ? pill_edge : pill_mid;
                }
            }

            OLED_WriteData(d);
        }
    }
}


/**
  * @brief  OLED初始化
  * @param  无
  * @retval 无
  */
void OLED_Init(void)
{
	uint32_t i, j;
	
	for (i = 0; i < 1000; i++)			//上电延时
	{
		for (j = 0; j < 1000; j++);
	}
	
	OLED_I2C_Init();			//端口初始化
	
	OLED_WriteCommand(0xAE);	//关闭显示
	
	OLED_WriteCommand(0xD5);	//设置显示时钟分频比/振荡器频率
	OLED_WriteCommand(0x80);
	
	OLED_WriteCommand(0xA8);	//设置多路复用率
	OLED_WriteCommand(0x3F);
	
	OLED_WriteCommand(0xD3);	//设置显示偏移
	OLED_WriteCommand(0x00);
	
	OLED_WriteCommand(0x40);	//设置显示开始行
	
	OLED_WriteCommand(0xA1);	//设置左右方向，0xA1正常 0xA0左右反置
	
	OLED_WriteCommand(0xC8);	//设置上下方向，0xC8正常 0xC0上下反置

	OLED_WriteCommand(0xDA);	//设置COM引脚硬件配置
	OLED_WriteCommand(0x12);
	
	OLED_WriteCommand(0x81);	//设置对比度控制
	OLED_WriteCommand(0xCF);

	OLED_WriteCommand(0xD9);	//设置预充电周期
	OLED_WriteCommand(0xF1);

	OLED_WriteCommand(0xDB);	//设置VCOMH取消选择级别
	OLED_WriteCommand(0x30);

	OLED_WriteCommand(0xA4);	//设置整个显示打开/关闭

	OLED_WriteCommand(0xA6);	//设置正常/倒转显示

	OLED_WriteCommand(0x8D);	//设置充电泵
	OLED_WriteCommand(0x14);

	OLED_WriteCommand(0xAF);	//开启显示
		
	OLED_Clear();				//OLED清屏
}
