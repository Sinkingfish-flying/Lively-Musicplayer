#include "RC522.h"
#include "main.h"
extern uint8_t RC522_SPI_ReadWriteByte(uint8_t TxData);
static void RC522_Delay(uint32_t ms) {
    uint32_t i, j;
    for (i = 0; i < ms; i++)
        for (j = 0; j < 8000; j++); // 粗略延时，避免在驱动里用 FreeRTOS 延时导致嵌套问题
}

// ---------------- 底层寄存器操作 ----------------

static void Write_RC522(uint8_t addr, uint8_t val) {
    RC522_CS_Enable();
    RC522_SPI_ReadWriteByte((addr << 1) & 0x7E); // 地址格式：0XXXXXX0
    RC522_SPI_ReadWriteByte(val);
    RC522_CS_Disable();
}

uint8_t Read_RC522(uint8_t addr) {
    uint8_t val;
    RC522_CS_Enable();
    RC522_SPI_ReadWriteByte(((addr << 1) & 0x7E) | 0x80); // 地址格式：1XXXXXX0 (读模式)
    val = RC522_SPI_ReadWriteByte(0x00); // 发送空字节换取数据
    RC522_CS_Disable();
    return val;
}

static void SetBitMask(uint8_t reg, uint8_t mask) {
    uint8_t tmp = Read_RC522(reg);
    Write_RC522(reg, tmp | mask);
}

static void ClearBitMask(uint8_t reg, uint8_t mask) {
    uint8_t tmp = Read_RC522(reg);
    Write_RC522(reg, tmp & (~mask));
}

// ---------------- 核心功能实现 ----------------

// 软件复位 RC522
void PcdReset(void) {
    Write_RC522(CommandReg, PCD_RESETPHASE);
    RC522_Delay(50); // 等待复位完成
    
    // 复位后必须重新配置定时器和工作模式
    Write_RC522(ModeReg, 0x3D);
    Write_RC522(TReloadRegL, 30);
    Write_RC522(TReloadRegH, 0);
    Write_RC522(TModeReg, 0x8D);
    Write_RC522(TPrescalerReg, 0x3E);
    Write_RC522(TxAutoReg, 0x40); // 100%ASK
		Write_RC522(0x26, 0x7F); // 0x26 是 RxGainReg 寄存器
}

// 开启天线发射电磁波
void PcdAntennaOn(void) {
    uint8_t i = Read_RC522(TxControlReg);
    if (!(i & 0x03)) {
        SetBitMask(TxControlReg, 0x03);
    }
}

// 内部核心：与卡片通信 (收发数据)
static char PcdComMF522(uint8_t command, uint8_t *sendData, uint8_t sendLen, uint8_t *backData, uint32_t *backLen) 
{
    char status = MI_ERR;
    uint8_t irqEn = 0x00, waitIRq = 0x00, lastBits, n, i;
    uint32_t delay_count; 
    
    if (command == PCD_TRANSCEIVE) {
        irqEn = 0x77;
        waitIRq = 0x30; // 接收到数据或定时器中断
    }

    // 正确写入 0x02 寄存器使能中断，并清除 0x04 寄存器标志位
    Write_RC522(ComIEnReg, irqEn | 0x80); 
    ClearBitMask(ComIrqReg, 0x80);        
    
    Write_RC522(CommandReg, PCD_IDLE);    

    // 必须使用 SetBitMask 置 1 来刷新 FIFO 缓存
    SetBitMask(FIFOLevelReg, 0x80);       

    // 写入数据到 FIFO
    for (i = 0; i < sendLen; i++) {
        Write_RC522(FIFODataReg, sendData[i]);
    }

    Write_RC522(CommandReg, command); // 执行命令
    if (command == PCD_TRANSCEIVE) {
        SetBitMask(BitFramingReg, 0x80); // 启动发送
    }

    // 轮询等待通信完成 (保持 32 位大容量防超时)
    delay_count = 20000;
    do {
        n = Read_RC522(ComIrqReg);
        delay_count--;
    } while ((delay_count != 0) && !(n & 0x01) && !(n & waitIRq));

    ClearBitMask(BitFramingReg, 0x80);

    if (delay_count != 0) {
        if (!(Read_RC522(ErrorReg) & 0x1B)) { // 检查有无错误
            status = MI_OK;
            if (n & irqEn & 0x01) status = MI_NOTAGERR; // 没找到卡
            
            if (command == PCD_TRANSCEIVE) {
                n = Read_RC522(FIFOLevelReg);
                lastBits = Read_RC522(ControlReg) & 0x07;
                if (lastBits) *backLen = (n - 1) * 8 + lastBits;
                else *backLen = n * 8;
                
                if (n == 0) n = 1;
                if (n > 16) n = 16;
                for (i = 0; i < n; i++) {
                    backData[i] = Read_RC522(FIFODataReg);
                }
            }
        } else {
            status = MI_ERR;
        }
    }
    SetBitMask(ControlReg, 0x80);           
    Write_RC522(CommandReg, PCD_IDLE); 
    
    return status;
}

char PcdRequest(uint8_t reqMode, uint8_t *TagType) 
{
    char status;
    uint32_t backBits;
    
    Write_RC522(BitFramingReg, 0x07); // TxLastBists = BitFramingReg[2..0]
    
    TagType[0] = reqMode;
    status = PcdComMF522(PCD_TRANSCEIVE, TagType, 1, TagType, &backBits);
    
    if ((status != MI_OK) || (backBits != 0x10)) 
		{
        status = MI_ERR;
    }
    return status;
}

//防冲突 (读取卡片物理 UID)
char PcdAnticoll(uint8_t *snr) 
{
    char status;
    uint8_t i, snr_check = 0;
    uint32_t unLen;
    
    ClearBitMask(Status2Reg, 0x08); // 清除 Crypto1 标志位
    Write_RC522(BitFramingReg, 0x00);
    Write_RC522(CollReg, 0x80);     // 开启所有接收位清除冲突
    
    snr[0] = PICC_ANTICOLL;
    snr[1] = 0x20;
    
    status = PcdComMF522(PCD_TRANSCEIVE, snr, 2, snr, &unLen);
    
    if (status == MI_OK) 
		{
        // 校验读取到的 4 字节 UID + 1 字节 BCC
        for (i = 0; i < 4; i++) 
			  {
            snr_check ^= snr[i];
        }
        if (snr_check != snr[4]) 
				{
            status = MI_ERR;
        }
    }
    return status;
}
