#include "VL53L0X.h"

// I2C 引脚定义
#define SCL_PIN GPIO_Pin_0
#define SDA_PIN GPIO_Pin_1
#define I2C_PORT GPIOB

// 寄存器级电平翻转宏 (追求极致速度与稳定)
#define SCL_H()  GPIO_SetBits(I2C_PORT, SCL_PIN)
#define SCL_L()  GPIO_ResetBits(I2C_PORT, SCL_PIN)
#define SDA_H()  GPIO_SetBits(I2C_PORT, SDA_PIN)
#define SDA_L()  GPIO_ResetBits(I2C_PORT, SDA_PIN)
#define SDA_IN() GPIO_ReadInputDataBit(I2C_PORT, SDA_PIN)

#define VL53L0X_ADDR 0x52 // 模块默认 I2C 地址 (0x29 << 1)

static void I2C_Delay(void) 
{
    volatile uint8_t i = 15; 
    while(i--);
}

// 软件 I2C 初始化
static void VL53L0X_I2C_Init(void) 
{
    GPIO_InitTypeDef GPIO_InitStructure;
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    
    GPIO_InitStructure.GPIO_Pin = SCL_PIN | SDA_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_OD; // 开漏输出
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(I2C_PORT, &GPIO_InitStructure);
    
    SCL_H();
    SDA_H();
}

// 起始与停止信号
static void I2C_Start(void) 
{
    SDA_H(); SCL_H(); I2C_Delay();
    SDA_L(); I2C_Delay(); SCL_L(); I2C_Delay();
}

static void I2C_Stop(void) 
{
    SCL_L(); SDA_L(); I2C_Delay();
    SCL_H(); I2C_Delay(); SDA_H(); I2C_Delay();
}

// 等待应答
static uint8_t I2C_WaitAck(void) 
{
    uint8_t timeout = 0;
    SDA_H(); I2C_Delay(); SCL_H(); I2C_Delay();
    while (SDA_IN()) {
        timeout++;
        if (timeout > 250) { I2C_Stop(); return 1; }
    }
    SCL_L();
    return 0;
}

// 发送接收字节
static void I2C_SendByte(uint8_t data) 
{
    for (uint8_t i = 0; i < 8; i++) 
		{
        if (data & 0x80) SDA_H(); 
				else SDA_L();
        data <<= 1;
        I2C_Delay(); SCL_H(); I2C_Delay(); SCL_L(); I2C_Delay();
    }
}

static uint8_t I2C_ReadByte(uint8_t ack) 
{
    uint8_t data = 0;
    SDA_H();
    for (uint8_t i = 0; i < 8; i++) 
		{
        data <<= 1;
        SCL_H(); I2C_Delay();
        if (SDA_IN()) data++;
        SCL_L(); I2C_Delay();
    }
    if(ack) { SDA_L(); I2C_Delay(); SCL_H(); I2C_Delay(); SCL_L(); }
    else    { SDA_H(); I2C_Delay(); SCL_H(); I2C_Delay(); SCL_L(); }
    return data;
}

// 寄存器读写
static void WriteReg(uint8_t reg, uint8_t data) 
{
    I2C_Start(); I2C_SendByte(VL53L0X_ADDR); I2C_WaitAck();
    I2C_SendByte(reg); I2C_WaitAck();
    I2C_SendByte(data); I2C_WaitAck();
    I2C_Stop();
}

static uint8_t ReadReg(uint8_t reg) 
{
    uint8_t data;
    I2C_Start(); I2C_SendByte(VL53L0X_ADDR); I2C_WaitAck();
    I2C_SendByte(reg); I2C_WaitAck();
    I2C_Start(); I2C_SendByte(VL53L0X_ADDR | 0x01); I2C_WaitAck();
    data = I2C_ReadByte(0); I2C_Stop();
    return data;
}


void VL53L0X_Init(void) 
{
    VL53L0X_I2C_Init();
    // 唤醒后利用芯片出厂自带的默认校准参数，直接待机准备测距
}

uint16_t VL53L0X_ReadDistance(void) 
{
    uint16_t distance = 8190; 
    uint16_t timeout = 0;
    
    // 写入 0x01 触发一次单次测距
    WriteReg(0x00, 0x01);
    
    // 轮询状态寄存器，等待测距完成 (最低 3 位翻转)
    while ((ReadReg(0x14) & 0x07) == 0) 
		{
        timeout++;
        if(timeout > 2000) return 8190; // 超时防死机
    }
    
    // 读取 16 位距离 (高位0x1E，低位0x1F)
    distance = ReadReg(0x1E) << 8;
    distance |= ReadReg(0x1F);
    
    // 清除中断标志，为下次测距做准备
    WriteReg(0x0B, 0x01);
    
    if(distance > 2000 || distance < 10) return 8190; // 过滤无反射物和瞎点
    return distance;
}
