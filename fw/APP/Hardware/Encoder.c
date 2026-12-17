#include "Encoder.h"
void Encoder_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure;
    
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOB, ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM4, ENABLE);

    // PB6(A相), PB7(B相), PB5(SW按键) 全部配置为上拉输入
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_5 | GPIO_Pin_6 | GPIO_Pin_7;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU; 
    GPIO_Init(GPIOB, &GPIO_InitStructure);

    TIM_TimeBaseStructure.TIM_Period = 65535;
    TIM_TimeBaseStructure.TIM_Prescaler = 0;
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseStructure.TIM_CounterMode = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM4, &TIM_TimeBaseStructure);

    TIM_EncoderInterfaceConfig(TIM4, TIM_EncoderMode_TI12, TIM_ICPolarity_Falling, TIM_ICPolarity_Falling);
    TIM_SetCounter(TIM4, 10000);
    TIM_Cmd(TIM4, ENABLE);
}
// 获取编码器的相对变化量 (放入任务中轮询)
int16_t Encoder_GetDelta(void)
{
    static uint16_t last_count = 10000;
    uint16_t current_count = TIM_GetCounter(TIM4);
    int16_t delta = (int16_t)(current_count - last_count);
    
    // EC11 通常转一格会触发 4 个脉冲 (或者 2 个)，这里除以 4 换算成物理“格”数
    if (delta >= 4 || delta <= -4) {
        last_count = current_count;
        return (delta / 4); // 返回正数(顺时针)或负数(逆时针)
    }
    return 0; 
}
