/**
  ******************************************************************************
  * @file    stm32f4xx_it.c
  * @brief   中断服务函数与异常软件陷阱（抗干扰兜底）
  ******************************************************************************
  */

#include "stm32f4xx_hal.h"
#include "stm32f4xx_it.h"
#include "hw_io.h"

extern UART_HandleTypeDef g_huart1;

/* ======================== Cortex-M4 异常软件陷阱 ========================== */
/* 若因强电磁干扰导致程序跑飞触发硬件异常，不死循环卡死，而是触发热复位恢复 */

void NMI_Handler(void)
{
    NVIC_SystemReset();
}

void HardFault_Handler(void)
{
    NVIC_SystemReset();
}

void MemManage_Handler(void)
{
    NVIC_SystemReset();
}

void BusFault_Handler(void)
{
    NVIC_SystemReset();
}

void UsageFault_Handler(void)
{
    NVIC_SystemReset();
}

/* ======================== 系统节拍与外设中断 ============================== */

void SysTick_Handler(void)
{
    HAL_IncTick();
    HAL_SYSTICK_IRQHandler();
}

void USART1_IRQHandler(void)
{
    HAL_UART_IRQHandler(&g_huart1);
}

void EXTI15_10_IRQHandler(void)
{
    HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_13);
}

/* ======================== HAL 回调（仅置标志，不做耗时操作） ============== */

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_13)
    {
        HwIO_NotifyKeyIrq();
    }
}
