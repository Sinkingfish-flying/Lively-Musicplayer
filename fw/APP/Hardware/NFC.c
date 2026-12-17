#include "NFC.h"
// 延时函数 (防止在 FreeRTOS 调度器启动前调用 vTaskDelay 报错)
static void RC522_HardDelay(uint32_t ms) 
{
    volatile uint32_t i, j;
    for (i = 0; i < ms; i++)
        for (j = 0; j < 8000; j++);
}

void RC522_SPI_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    // 开启 GPIOB 时钟
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);

    // PB11(RST), PB12(CS), PB13(SCK), PB15(MOSI) 配置为普通推挽输出
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_11 | GPIO_Pin_12 | GPIO_Pin_13 | GPIO_Pin_15;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    // PB14(MISO) 配置为上拉输入 (防止悬空或弱信号时读到全 0 乱码)
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_14;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOB, &GPIO_InitStructure);
	
    RC522_CS_Disable();
    RC522_RST_Low();       // 强行按住复位
    RC522_HardDelay(50);   // 保持 50ms 断电状态
    RC522_RST_High();      // 重新唤醒
    RC522_HardDelay(50);   // 等待内部振荡器稳定
    
    GPIO_ResetBits(GPIOB, GPIO_Pin_13); // SCK 初始拉低，符合 SPI 模式 0
}

// 纯软件模拟 SPI 时序 (加入抗干扰和降速延时)
uint8_t RC522_SPI_ReadWriteByte(uint8_t TxData)
{
    uint8_t i, RxData = 0;
    volatile uint8_t delay; // 防止被编译器优化的微观延时变量
    
    for(i = 0; i < 8; i++)
    {
        // 1. 准备 MOSI
        if(TxData & 0x80) GPIO_SetBits(GPIOB, GPIO_Pin_15);
        else              GPIO_ResetBits(GPIOB, GPIO_Pin_15);
        TxData <<= 1;
        
        // 适当延时，等待电平攀升稳定
        for(delay = 0; delay < 10; delay++); 
        
        // 2. 拉高 SCK
        GPIO_SetBits(GPIOB, GPIO_Pin_13); 
        
        // 保持高电平，给 RC522 充足的采样时间
        for(delay = 0; delay < 10; delay++); 
        
        // 3. 读取 MISO
        RxData <<= 1;
        if(GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_14)) {
            RxData |= 0x01;
        }
        
        // 4. 拉低 SCK
        GPIO_ResetBits(GPIOB, GPIO_Pin_13); 
        for(delay = 0; delay < 10; delay++); 
    }
    return RxData;
}

// 获取 RC522 固件版本 
uint8_t RC522_ReadVersion(void) 
{
    uint8_t val;
    
    RC522_CS_Enable();  // 1. 拉低片选，开始通信
    
    // 发送读指令 (0x80) 和 VersionReg 的地址 (0x37 移位)
    // 组合计算结果实际发送的是 0xEE
    RC522_SPI_ReadWriteByte(((0x37 << 1) & 0x7E) | 0x80); 
    
    // 发送空字节，换取 RC522 吐出真实的版本号数据
    val = RC522_SPI_ReadWriteByte(0x00); 
    
    RC522_CS_Disable(); // 4. 拉高片选，结束通信
    
    return val;
}
