#include "MAX7219.h"

uint16_t MAX7219_Buffer[32] = {0}; // 显存全空初始化

// 硬件 SPI 或软件发送单字节函数 
#define MAX7219_CS_L()   GPIO_ResetBits(GPIOA, GPIO_Pin_4)
#define MAX7219_CS_H()   GPIO_SetBits(GPIOA, GPIO_Pin_4)
#define MAX7219_CLK_L()  GPIO_ResetBits(GPIOA, GPIO_Pin_5)
#define MAX7219_CLK_H()  GPIO_SetBits(GPIOA, GPIO_Pin_5)
#define MAX7219_DIN_L()  GPIO_ResetBits(GPIOA, GPIO_Pin_7)
#define MAX7219_DIN_H()  GPIO_SetBits(GPIOA, GPIO_Pin_7)

static void SendByte(uint8_t data)
{
    for(uint8_t i = 0; i < 8; i++)
    {
        MAX7219_CLK_L();
        if(data & 0x80) MAX7219_DIN_H();
        else            MAX7219_DIN_L();
        data <<= 1;
        MAX7219_CLK_H();
    }
}

// 向所有 8 个芯片的同一个寄存器写入相同指令
static void WriteCmdToAll(uint8_t addr, uint8_t dat)
{
    MAX7219_CS_L();
    for(uint8_t i = 0; i < 8; i++) // 级联了 8 个芯片
    {
        SendByte(addr);
        SendByte(dat);
    }
    MAX7219_CS_H();
}

void MAX7219_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);

    // 先预设引脚电平，再初始化 GPIO，减少配置瞬间的毛刺
    MAX7219_CS_H();
    MAX7219_CLK_L();
    MAX7219_DIN_L();

    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_4 | GPIO_Pin_5 | GPIO_Pin_7;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    // 先强制进入关断模式并关闭显示测试，防止配置过程乱闪
    WriteCmdToAll(0x0C, 0x00); // 关断模式
    WriteCmdToAll(0x0F, 0x00); // 关闭显示测试
    WriteCmdToAll(0x09, 0x00); // 不译码
    WriteCmdToAll(0x0B, 0x07); // 扫描全部 8 行
    WriteCmdToAll(0x0A, 0x01); // 极低亮度

    // 在黑屏状态下，把芯片内部 8 行显存全部清零
    for (uint8_t r = 1; r <= 8; r++) {
        WriteCmdToAll(r, 0x00);
    }

    // 全部清理干净后，最后再打开显示
    WriteCmdToAll(0x0C, 0x01); // 退出关断模式，正常工作
}

// 定义 32列 x 16行 的二维画布，每行 4 个字节 (4 * 8 = 32 位)
uint8_t Canvas[16][4] = {0}; 

// 绘制实体柱子与悬浮雪花点
void MAX7219_DrawColumn_WithPeak(uint8_t x, uint8_t bar_h, uint8_t peak_h)
{
    if(x > 31) return;
    if(bar_h > 16) bar_h = 16;
    if(peak_h > 16) peak_h = 16;
    
    uint8_t byte_idx = x / 8;
    uint8_t bit_idx = x % 8; 
    
    for(uint8_t y = 0; y < 16; y++)
    {
        if(y < bar_h) 
				{
            //  实体光柱：全亮
            Canvas[y][byte_idx] |= (1 << bit_idx);  
        } 
				else if (peak_h > 0 && y == (peak_h - 1)) 
				{
            //  悬浮的雪花点：在柱子上方亮起单颗 LED
            Canvas[y][byte_idx] |= (1 << bit_idx);
        } 
				else 
				{
            // 背景黑空：熄灭
            Canvas[y][byte_idx] &= ~(1 << bit_idx); 
        }
    }
}

// 字节镜像翻转函数 (将 0b10000000 变成 0b00000001)
// 专治屏幕 180 度倒置引起的左右反转问题
static uint8_t ReverseByte(uint8_t b) 
{
    b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
    b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
    b = (b & 0xAA) >> 1 | (b & 0x55) << 1;
    return b;
}

// 32x16 双层屏幕级联推流 (适配上半屏 180度倒置接法)
void MAX7219_Refresh(void)
{
    // r 对应 MAX7219 内部的 8 行寄存器 (1~8)
    for(uint8_t r = 1; r <= 8; r++) 
    {
        MAX7219_CS_L();
        
        // 发送上半屏 (物理芯片 8 -> 5) ---
        // 硬件被旋转了 180 度，所以行地址和列地址都要进行逆向映射
        
        // 行映射：内部的 r=1 是物理的底 (映射画布的 y=8)
        uint8_t y_top = 7 + r; 
        
        // 列映射：物理最左边是芯片8，最右边是芯片5。且字节内的 8 个位也要翻转
        SendByte(r); SendByte(ReverseByte(Canvas[y_top][0])); // 芯片 8 (物理最左，对应画布[0])
        SendByte(r); SendByte(ReverseByte(Canvas[y_top][1])); // 芯片 7
        SendByte(r); SendByte(ReverseByte(Canvas[y_top][2])); // 芯片 6
        SendByte(r); SendByte(ReverseByte(Canvas[y_top][3])); // 芯片 5 (物理最右，对应画布[3])
        
        // 发送下半屏 (物理芯片 4 -> 1) ---
        // 下半屏是正向放置的，正常映射
        
        // 行映射：内部的 r=1 是物理的顶 (映射画布的 y=7)
        uint8_t y_bot = 8 - r;
        
        // 列映射：物理最左边是芯片1，最右边是芯片4。正常传输无需翻转
        SendByte(r); SendByte(Canvas[y_bot][3]); // 芯片 4 (物理最右，对应画布[3])
        SendByte(r); SendByte(Canvas[y_bot][2]); // 芯片 3
        SendByte(r); SendByte(Canvas[y_bot][1]); // 芯片 2
        SendByte(r); SendByte(Canvas[y_bot][0]); // 芯片 1 (物理最左，对应画布[0])
        
        MAX7219_CS_H();
    }
}

void MAX7219_SetCol(uint8_t col, uint8_t data)
{
    if (col > 31) return;

    uint8_t byte_idx = col / 8;
    uint8_t bit_idx  = col % 8;

    // 先清空该列全部 16 行
    for (uint8_t y = 0; y < 16; y++)
    {
        Canvas[y][byte_idx] &= ~(1 << bit_idx);
    }

    // 把 8 位动画数据映射到中间 8 行 (y = 11 往下到 y = 4)
    for (uint8_t bit = 0; bit < 8; bit++)
    {
        if (data & (1 << bit))
        {
            Canvas[11 - bit][byte_idx] |= (1 << bit_idx);
        }
    }
}

// 清空整个 32x16 画布
void MAX7219_ClearCanvas(void)
{
    for (uint8_t y = 0; y < 16; y++)
        for (uint8_t b = 0; b < 4; b++)
            Canvas[y][b] = 0;
}

//  在任意坐标 (x, y) 画点 (on=1亮, 0灭)
void MAX7219_DrawPixel(int8_t x, int8_t y, uint8_t on)
{
    if (x < 0 || x > 31 || y < 0 || y > 15) return;
    if (on) Canvas[y][x / 8] |=  (1 << (x % 8));
    else    Canvas[y][x / 8] &= ~(1 << (x % 8));
}

// 动态调节全局亮度 (level: 0~5 即可，防止 USB 过流)
void MAX7219_SetBrightness(uint8_t level)
{
    if (level > 5) level = 5;
    WriteCmdToAll(0x0A, level);
}
