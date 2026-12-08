/**
  ******************************************************************************
  * @file    stm32f4xx_hal_msp.c
  * @brief   HAL 底层外设时钟、引脚复用与 DMA 初始化 (MSP)
  ******************************************************************************
  */

#include "stm32f4xx_hal.h"

extern DMA_HandleTypeDef g_hdma_adc3;

void HAL_MspInit(void)
{
    HAL_NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);

    HAL_NVIC_SetPriority(MemoryManagement_IRQn, 0, 0);
    HAL_NVIC_SetPriority(BusFault_IRQn, 0, 0);
    HAL_NVIC_SetPriority(UsageFault_IRQn, 0, 0);
    HAL_NVIC_SetPriority(SVCall_IRQn, 0, 0);
    HAL_NVIC_SetPriority(DebugMonitor_IRQn, 0, 0);
    HAL_NVIC_SetPriority(PendSV_IRQn, 0, 0);
    HAL_NVIC_SetPriority(SysTick_IRQn, 0, 0);
}

void HAL_UART_MspInit(UART_HandleTypeDef *huart)
{
    GPIO_InitTypeDef GPIO_InitStruct;

    if (huart->Instance == USART1)
    {
        __USART1_CLK_ENABLE();
        __GPIOA_CLK_ENABLE();

        /* PA9 -> USART1_TX, PA10 -> USART1_RX */
        GPIO_InitStruct.Pin = GPIO_PIN_9 | GPIO_PIN_10;
        GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
        GPIO_InitStruct.Pull = GPIO_PULLUP;
        GPIO_InitStruct.Speed = GPIO_SPEED_HIGH;
        GPIO_InitStruct.Alternate = GPIO_AF7_USART1;
        HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

        HAL_NVIC_SetPriority(USART1_IRQn, 2, 0);
        HAL_NVIC_EnableIRQ(USART1_IRQn);
    }
}

void HAL_UART_MspDeInit(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        __USART1_CLK_DISABLE();
        HAL_GPIO_DeInit(GPIOA, GPIO_PIN_9 | GPIO_PIN_10);
        HAL_NVIC_DisableIRQ(USART1_IRQn);
    }
}

void HAL_I2C_MspInit(I2C_HandleTypeDef *hi2c)
{
    GPIO_InitTypeDef GPIO_InitStruct;

    if (hi2c->Instance == I2C1)
    {
        __GPIOB_CLK_ENABLE();

        /* PB6 -> I2C1_SCL, PB7 -> I2C1_SDA */
        GPIO_InitStruct.Pin = GPIO_PIN_6 | GPIO_PIN_7;
        GPIO_InitStruct.Mode = GPIO_MODE_AF_OD;
        GPIO_InitStruct.Pull = GPIO_PULLUP;
        GPIO_InitStruct.Speed = GPIO_SPEED_HIGH;
        GPIO_InitStruct.Alternate = GPIO_AF4_I2C1;
        HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

        __I2C1_CLK_ENABLE();
    }
}

void HAL_I2C_MspDeInit(I2C_HandleTypeDef *hi2c)
{
    if (hi2c->Instance == I2C1)
    {
        __I2C1_CLK_DISABLE();
        HAL_GPIO_DeInit(GPIOB, GPIO_PIN_6 | GPIO_PIN_7);
    }
}

void HAL_ADC_MspInit(ADC_HandleTypeDef *hadc)
{
    GPIO_InitTypeDef GPIO_InitStruct;

    if (hadc->Instance == ADC3)
    {
        __ADC3_CLK_ENABLE();
        __GPIOF_CLK_ENABLE();
        __DMA2_CLK_ENABLE();

        /* PF6~PF9 -> ADC3_IN4 ~ ADC3_IN7 */
        GPIO_InitStruct.Pin = GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9;
        GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
        GPIO_InitStruct.Pull = GPIO_NOPULL;
        HAL_GPIO_Init(GPIOF, &GPIO_InitStruct);

        /* DMA2 Stream0 Channel2 循环采集 4 路 ADC3 */
        g_hdma_adc3.Instance = DMA2_Stream0;
        g_hdma_adc3.Init.Channel = DMA_CHANNEL_2;
        g_hdma_adc3.Init.Direction = DMA_PERIPH_TO_MEMORY;
        g_hdma_adc3.Init.PeriphInc = DMA_PINC_DISABLE;
        g_hdma_adc3.Init.MemInc = DMA_MINC_ENABLE;
        g_hdma_adc3.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
        g_hdma_adc3.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
        g_hdma_adc3.Init.Mode = DMA_CIRCULAR;
        g_hdma_adc3.Init.Priority = DMA_PRIORITY_MEDIUM;
        g_hdma_adc3.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
        g_hdma_adc3.Init.FIFOThreshold = DMA_FIFO_THRESHOLD_FULL;
        g_hdma_adc3.Init.MemBurst = DMA_MBURST_SINGLE;
        g_hdma_adc3.Init.PeriphBurst = DMA_PBURST_SINGLE;
        HAL_DMA_Init(&g_hdma_adc3);

        __HAL_LINKDMA(hadc, DMA_Handle, g_hdma_adc3);
    }
}

void HAL_ADC_MspDeInit(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC3)
    {
        __ADC3_CLK_DISABLE();
        HAL_GPIO_DeInit(GPIOF, GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9);
        HAL_DMA_DeInit(hadc->DMA_Handle);
    }
}

void HAL_RNG_MspInit(RNG_HandleTypeDef *hrng)
{
    if (hrng->Instance == RNG)
    {
        __HAL_RCC_RNG_CLK_ENABLE();
    }
}

void HAL_RNG_MspDeInit(RNG_HandleTypeDef *hrng)
{
    if (hrng->Instance == RNG)
    {
        __HAL_RCC_RNG_CLK_DISABLE();
    }
}
