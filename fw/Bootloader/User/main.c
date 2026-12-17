#include "main.h"
volatile uint32_t g_sys_tick = 0;       // 1ms 系统节拍
volatile uint8_t  g_in_upgrade = 0;     // 1 = 已收到升级指令，取消超时自动跳转

// 串口接收状态机
typedef enum {
    STATE_HEAD_0 = 0,
    STATE_HEAD_1,
    STATE_ADDR,
    STATE_CMD,
    STATE_LEN_L,
    STATE_LEN_H,
    STATE_PAYLOAD_CRC_TAIL
} RxState_t;

volatile RxState_t g_rx_state = STATE_HEAD_0;
uint8_t  g_rx_buf[RX_BUF_MAX];
volatile uint16_t g_rx_idx = 0;
volatile uint16_t g_rx_expected = 0;    // 整帧预期总长度 (Len + 10)
volatile uint8_t  g_frame_ready = 0;    // 1 = 收到一帧完整数据，等主循环处理


int main(void)
{
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_PWR | RCC_APB1Periph_BKP, ENABLE);
		PWR_BackupAccessCmd(ENABLE);

		if (BKP_ReadBackupRegister(BKP_DR1) == 0x5AA5)
		{
				BKP_WriteBackupRegister(BKP_DR1, 0x0000); // 立刻清零，防止下次死循环在 Boot
				g_in_upgrade = 1;                         // 直接锁定升级模式，取消 5 秒超时跳转
		}
		NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);
    SysTick_Init_1ms();
		OLED_Init();
		MAX7219_Init();
    USART1_Init(115200);		
    while (1)
    {
        
				if (g_frame_ready)
        {
            Boot_ProcessFrame(g_rx_buf, g_rx_expected);
            g_frame_ready = 0;
        }
				if (g_in_upgrade)
        {
            UI_PlayUpgradeAnim();
        }
        else
        {
            UI_PlayBootAnim();

            if (g_sys_tick >= BOOT_WAIT_MS)
            {
                Boot_JumpToApp(APP_START_ADDR);
                g_sys_tick = 0; // App 为空则重置计时继续播放开机动画
            }
        }
    }
}

void SysTick_Handler(void)
{
    g_sys_tick++;
}

void USART1_IRQHandler(void)
{
    if (USART_GetITStatus(USART1, USART_IT_RXNE) != RESET)
    {
        uint8_t byte = (uint8_t)USART_ReceiveData(USART1);

        // 上一帧还没处理完时，先丢弃新字节防覆盖
        if (g_frame_ready) return;

        switch (g_rx_state)
        {
            case STATE_HEAD_0:
                if (byte == FRAME_HEAD_0) 
								{
                    g_rx_buf[0] = byte;
                    g_rx_state  = STATE_HEAD_1;
                }
                break;

            case STATE_HEAD_1:
                if (byte == FRAME_HEAD_1) 
								{
                    g_rx_buf[1] = byte;
                    g_rx_state  = STATE_ADDR;
                } 
								else if (byte == FRAME_HEAD_0) { g_rx_state  = STATE_HEAD_1; }// 兼容连续 0xAA 0xAA 0x55
								else { g_rx_state  = STATE_HEAD_0;}
                break;

            case STATE_ADDR:
                g_rx_buf[2] = byte;
                g_rx_state  = STATE_CMD;
                break;

            case STATE_CMD:
                g_rx_buf[3] = byte;
                g_rx_state  = STATE_LEN_L;
                break;

            case STATE_LEN_L:
                g_rx_buf[4] = byte;
                g_rx_state  = STATE_LEN_H;
                break;

            case STATE_LEN_H:
            {
                g_rx_buf[5] = byte;
                uint16_t data_len = g_rx_buf[4] | ((uint16_t)g_rx_buf[5] << 8);
                g_rx_expected = data_len + 10; // 总长 = Len + 头2 + 地址1 + 功能1 + 长度2 + CRC2 + 尾2

                if (g_rx_expected > RX_BUF_MAX) 
								{
                    g_rx_state = STATE_HEAD_0; // 长度非法，复位状态机
                } 
								else 
								{
                    g_rx_idx   = 6;
                    g_rx_state = STATE_PAYLOAD_CRC_TAIL;
                }
                break;
            }

            case STATE_PAYLOAD_CRC_TAIL:
                g_rx_buf[g_rx_idx++] = byte;
                if (g_rx_idx >= g_rx_expected) 
								{
                    g_frame_ready = 1;         // 整帧接收完成
                    g_rx_state    = STATE_HEAD_0;
                }
                break;
        }
    }
}
