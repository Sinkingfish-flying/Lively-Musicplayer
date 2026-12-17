#include "main.h"

TaskHandle_t AudioVisTask_Handler = NULL;
TaskHandle_t TestTask_Handler;
TaskHandle_t HostCmdTask_Handler = NULL;
QueueHandle_t xAudioCmdQueue = NULL;

int main(void)
{
    SCB->VTOR = FLASH_BASE | 0x4000; __enable_irq();
	
		// 必须配置中断优先级分组为 4（全抢占）
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_4);
    
    // 硬件外设初始化    
    LED_Init();
		USART1_Init(115200);
		USART2_Init();
    Audio_Sampling_Init();
		MAX7219_Init();
		RC522_SPI_Init();
		// 创建队列
		xAudioCmdQueue = xQueueCreate(10, sizeof(AudioCmd_t));
    // 创建测试任务
    xTaskCreate((TaskFunction_t )vTask_AudioCtrl,            // 任务函数
                (const char*    )"AudioCtrlTask",          // 任务名称
                (uint16_t       )128,                  // 任务堆栈大小 (单位:字, 即 128*4=512 字节)
                (void*          )NULL,                 // 传递给任务函数的参数
                (UBaseType_t    )1,                    // 任务优先级
                (TaskHandle_t*  )&TestTask_Handler);   // 任务句柄
    
		// 创建音频处理任务 (分配稍微大一点的堆栈 512，因为 FFT 比较吃内存)
		// 优先级设为 2 ，确保音频不卡顿
		xTaskCreate((TaskFunction_t )vTask_AudioVis, 
								(const char*    )"AudioVisTask", 
								(uint16_t       )512, 
								(void*          )NULL, 
								(UBaseType_t    )2, 
								(TaskHandle_t*  )&AudioVisTask_Handler); 
		xTaskCreate((TaskFunction_t )vTask_NFC, 
								(const char*    )"NFC_Task", 
								(uint16_t       )256, 
								(void*          )NULL, 
								(UBaseType_t    )2, 
								(TaskHandle_t*  )NULL);
		xTaskCreate((TaskFunction_t )vTask_Hover, 
                (const char *   )"Hover_Task", 
                (uint16_t       )256,          
                (void *         )NULL, 
                (UBaseType_t    )2,            
                (TaskHandle_t * )NULL);		
		xTaskCreate((TaskFunction_t )vTask_OLED_UI, 
                (const char *   )"OLED_UI_Task", 
                (uint16_t       )256,          
                (void *         )NULL, 
                (UBaseType_t    )1,            
                (TaskHandle_t * )NULL);		
		xTaskCreate((TaskFunction_t )vTask_HostCmd,
            (const char *   )"HostCmd_Task",
            (uint16_t       )192,
            (void *         )NULL,
            (UBaseType_t    )2,
            (TaskHandle_t * )&HostCmdTask_Handler);
    // 开启任务调度器，系统正式接管控制权
    vTaskStartScheduler();
    
    // 正常情况下，代码绝对不会运行到这里
    while (1)
    {
    }
}


void DMA1_Channel1_IRQHandler(void)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    //数组前半段填满（触发半满中断 HT）
    if(DMA_GetITStatus(DMA1_IT_HT1) != RESET)
    {
        DMA_ClearITPendingBit(DMA1_IT_HT1);
        if(AudioVisTask_Handler != NULL) {
            // 发送通知值 1，代表让任务去处理前半段数据
            xTaskNotifyFromISR(AudioVisTask_Handler, 1, eSetValueWithOverwrite, &xHigherPriorityTaskWoken);
        }
    }
    
    // 数组后半段填满（触发全满中断 TC）
    if(DMA_GetITStatus(DMA1_IT_TC1) != RESET)
    {
        DMA_ClearITPendingBit(DMA1_IT_TC1);
        if(AudioVisTask_Handler != NULL) {
            // 发送通知值 2，代表让任务去处理后半段数据
            xTaskNotifyFromISR(AudioVisTask_Handler, 2, eSetValueWithOverwrite, &xHigherPriorityTaskWoken);
        }
    }

    // 触发任务调度，让 FFT 任务立刻执行
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

volatile uint8_t  g_host_rx_buf[HOST_RX_BUF_SIZE];
volatile uint16_t g_host_rx_len  = 0;
volatile uint8_t g_host_rx_busy = 0; // 1=任务正在处理，中断暂不覆盖缓冲区

void USART1_IRQHandler(void)
{
    static uint8_t  rx_state = 0;
    static uint16_t rx_idx   = 0;
    static uint16_t expected_len = 0;

    if (USART_GetITStatus(USART1, USART_IT_RXNE) != RESET)
    {
        uint8_t ch = (uint8_t)USART_ReceiveData(USART1); // 先读出清 RXNE 标志
        if (g_host_rx_busy) return;                      // 上一帧还没处理完，丢弃防覆盖

        switch (rx_state)
        {
            case 0: // 帧头 0xAA
                if (ch == 0xAA) 
								{
                    g_host_rx_buf[0] = ch;
                    rx_state = 1;
                }
                break;

            case 1: // 帧头 0x55
                if (ch == 0x55) 
								{
                    g_host_rx_buf[1] = ch;
                    rx_idx   = 2;
                    rx_state = 2;
                } 
								else if (ch == 0xAA) {rx_state = 1;} 
								else {rx_state = 0;}
                break;

            case 2: // 接收 Addr(1) + Cmd(1) + Len(2)
                g_host_rx_buf[rx_idx++] = ch;
                if (rx_idx == 6) 
								{
                    uint16_t data_len = g_host_rx_buf[4] | ((uint16_t)g_host_rx_buf[5] << 8);
                    expected_len = data_len + 10; // 整帧长度 = Data长度 + 10字节固定开销

                    // 防缓冲区溢出保护
                    if (expected_len > HOST_RX_BUF_SIZE) {rx_state = 0;} 
										else {rx_state = 3;}
                }
                break;

            case 3: // 接收 Data + CRC16(2) + Tail(2)
                g_host_rx_buf[rx_idx++] = ch;
                if (rx_idx >= expected_len) 
								{
                    g_host_rx_len  = expected_len;
                    g_host_rx_busy = 1; // 加锁，交给任务处理
                    rx_state       = 0;
                    // 唤醒上位机指令处理任务
                    if (HostCmdTask_Handler != NULL) 
										{
                        BaseType_t xHigherPriorityTaskWoken = pdFALSE;
                        vTaskNotifyGiveFromISR(HostCmdTask_Handler, &xHigherPriorityTaskWoken);
                        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
                    }
                }
                break;

            default:
                rx_state = 0;
                break;
        }
    }
}



