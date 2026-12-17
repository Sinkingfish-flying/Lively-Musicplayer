#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* 确保包含了标准整数类型和系统时钟变量 */
#if defined(__ICCARM__) || defined(__CC_ARM) || defined(__GNUC__)
    #include <stdint.h>
    extern uint32_t SystemCoreClock;
#endif

#define configUSE_PREEMPTION        1   // 开启抢占式调度
#define configUSE_IDLE_HOOK         0
#define configUSE_TICK_HOOK         0
#define configCPU_CLOCK_HZ          ( ( unsigned long ) 72000000 ) // STM32F103 主频 72MHz
#define configTICK_RATE_HZ          ( ( TickType_t ) 1000 )        // 系统节拍 1ms
#define configMAX_PRIORITIES        ( 5 )                          // 任务最大优先级数量
#define configMINIMAL_STACK_SIZE    ( ( unsigned short ) 128 )     // 最小堆栈大小
#define configTOTAL_HEAP_SIZE       ( ( size_t ) ( 10 * 1024 ) )   // 动态内存堆大小 (给OS分配10KB)
#define configMAX_TASK_NAME_LEN     ( 16 )
#define configUSE_TRACE_FACILITY    0
#define configUSE_16_BIT_TICKS      0
#define configIDLE_SHOULD_YIELD     1

/* API 函数包含开关 */
#define INCLUDE_vTaskPrioritySet        1
#define INCLUDE_uxTaskPriorityGet       1
#define INCLUDE_vTaskDelete             1
#define INCLUDE_vTaskCleanUpResources   0
#define INCLUDE_vTaskSuspend            1
#define INCLUDE_vTaskDelayUntil         1
#define INCLUDE_vTaskDelay              1

/* Cortex-M 内核专属中断优先级配置 (关键!) */
#ifdef __NVIC_PRIO_BITS
    #define configPRIO_BITS         __NVIC_PRIO_BITS
#else
    #define configPRIO_BITS         4        // STM32 使用4位作为优先级
#endif

#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY         15 // 最低优先级
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY    5  // FreeRTOS可管理的最高中断优先级

#define configKERNEL_INTERRUPT_PRIORITY         ( configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS) )
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    ( configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS) )

/* 断言，用于调试时捕获错误 */
#define configASSERT( x ) if( ( x ) == 0 ) { taskDISABLE_INTERRUPTS(); for( ;; ); } 

/* 
 * 关键步骤：将 FreeRTOS 的内核中断映射到 STM32 的硬件中断向量表上 
 * 这样就不需要去改 port.c 里的汇编函数名了
 */
#define vPortSVCHandler SVC_Handler
#define xPortPendSVHandler PendSV_Handler
#define xPortSysTickHandler SysTick_Handler

#endif /* FREERTOS_CONFIG_H */
