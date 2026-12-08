/**
  ******************************************************************************
  * @file    stm32f4xx_hal_conf.h
  * @brief   STM32F4xx HAL 库裁剪配置文件（满足综合实验注意事项 #6）
  * @note    仅启用本工程实际使用的 HAL 外设模块，关闭所有未用模块以减小
  *          编译时间、降低 Flash 占用并缩小潜在攻击面。
  ******************************************************************************
  */

#ifndef __STM32F4xx_HAL_CONF_H
#define __STM32F4xx_HAL_CONF_H

#ifdef __cplusplus
extern "C" {
#endif

/* ########################## 模块编译开关裁剪 ############################## */
#define HAL_MODULE_ENABLED

/* ---- 本工程实际启用的 HAL 模块（共 11 个） ---- */
#define HAL_ADC_MODULE_ENABLED     /* 实验10: ADC3 模拟量采集与滤波 */
#define HAL_CORTEX_MODULE_ENABLED  /* SysTick 时基、NVIC 中断优先级、软复位 */
#define HAL_DMA_MODULE_ENABLED     /* ADC3 循环 DMA 采集 */
#define HAL_FLASH_MODULE_ENABLED   /* 168MHz 主频所需 Flash 等待周期配置 */
#define HAL_GPIO_MODULE_ENABLED    /* LED、非阻塞蜂鸣器、继电器、按键中断 */
#define HAL_I2C_MODULE_ENABLED     /* 实验9: ZLG7290 矩阵键盘与 8 位数码管 */
#define HAL_IWDG_MODULE_ENABLED    /* 独立看门狗（调试阶段由 APP_ENABLE_WDT=0 屏蔽） */
#define HAL_PWR_MODULE_ENABLED     /* Sleep 休眠模式（WFI 躲避干扰） */
#define HAL_RCC_MODULE_ENABLED     /* 系统时钟 168MHz/48MHz 与复位标志 RCC->CSR */
#define HAL_RNG_MODULE_ENABLED     /* 硬件真随机数发生器（抗攻击随机化） */
#define HAL_UART_MODULE_ENABLED    /* 实验6: USART1 日志输出与交互指令 */

/* ---- 未使用的 HAL 模块全部关闭（裁剪） ---- */
/* #define HAL_CAN_MODULE_ENABLED */
/* #define HAL_CRC_MODULE_ENABLED */
/* #define HAL_CRYP_MODULE_ENABLED */
/* #define HAL_DAC_MODULE_ENABLED */
/* #define HAL_DCMI_MODULE_ENABLED */
/* #define HAL_DMA2D_MODULE_ENABLED */
/* #define HAL_ETH_MODULE_ENABLED */
/* #define HAL_NAND_MODULE_ENABLED */
/* #define HAL_NOR_MODULE_ENABLED */
/* #define HAL_PCCARD_MODULE_ENABLED */
/* #define HAL_SRAM_MODULE_ENABLED */
/* #define HAL_SDRAM_MODULE_ENABLED */
/* #define HAL_HASH_MODULE_ENABLED */
/* #define HAL_I2S_MODULE_ENABLED */
/* #define HAL_LTDC_MODULE_ENABLED */
/* #define HAL_RTC_MODULE_ENABLED */
/* #define HAL_SAI_MODULE_ENABLED */
/* #define HAL_SD_MODULE_ENABLED */
/* #define HAL_SPI_MODULE_ENABLED */
/* #define HAL_TIM_MODULE_ENABLED */
/* #define HAL_USART_MODULE_ENABLED */
/* #define HAL_IRDA_MODULE_ENABLED */
/* #define HAL_SMARTCARD_MODULE_ENABLED */
/* #define HAL_WWDG_MODULE_ENABLED */
/* #define HAL_PCD_MODULE_ENABLED */
/* #define HAL_HCD_MODULE_ENABLED */
/* #define HAL_DSI_MODULE_ENABLED */
/* #define HAL_QSPI_MODULE_ENABLED */
/* #define HAL_CEC_MODULE_ENABLED */
/* #define HAL_FMPI2C_MODULE_ENABLED */
/* #define HAL_SPDIFRX_MODULE_ENABLED */
/* #define HAL_DFSDM_MODULE_ENABLED */
/* #define HAL_LPTIM_MODULE_ENABLED */

/* ########################## 晶振与时钟参数 ################################ */
#if !defined (HSE_VALUE)
  #define HSE_VALUE              ((uint32_t)25000000U) /*!< 外部高速晶振 25 MHz */
#endif

#if !defined (HSE_STARTUP_TIMEOUT)
  #define HSE_STARTUP_TIMEOUT    ((uint32_t)5000U)
#endif

#if !defined (HSI_VALUE)
  #define HSI_VALUE              ((uint32_t)16000000U)
#endif

#if !defined (LSI_VALUE)
  #define LSI_VALUE              ((uint32_t)32000U)
#endif

#if !defined (LSE_VALUE)
  #define LSE_VALUE              ((uint32_t)32768U)
#endif

#if !defined (EXTERNAL_CLOCK_VALUE)
  #define EXTERNAL_CLOCK_VALUE   ((uint32_t)12288000U)
#endif

/* ########################### 系统配置 ##################################### */
#define VDD_VALUE                ((uint32_t)3300U)
#define TICK_INT_PRIORITY        ((uint32_t)0x0FU)
#define USE_RTOS                 0U
#define PREFETCH_ENABLE          1U
#define INSTRUCTION_CACHE_ENABLE 1U
#define DATA_CACHE_ENABLE        1U

/* ########################## 头文件按需包含 ################################ */
#ifdef HAL_RCC_MODULE_ENABLED
  #include "stm32f4xx_hal_rcc.h"
#endif

#ifdef HAL_GPIO_MODULE_ENABLED
  #include "stm32f4xx_hal_gpio.h"
#endif

#ifdef HAL_DMA_MODULE_ENABLED
  #include "stm32f4xx_hal_dma.h"
#endif

#ifdef HAL_CORTEX_MODULE_ENABLED
  #include "stm32f4xx_hal_cortex.h"
#endif

#ifdef HAL_ADC_MODULE_ENABLED
  #include "stm32f4xx_hal_adc.h"
#endif

#ifdef HAL_FLASH_MODULE_ENABLED
  #include "stm32f4xx_hal_flash.h"
#endif

#ifdef HAL_I2C_MODULE_ENABLED
  #include "stm32f4xx_hal_i2c.h"
#endif

#ifdef HAL_IWDG_MODULE_ENABLED
  #include "stm32f4xx_hal_iwdg.h"
#endif

#ifdef HAL_PWR_MODULE_ENABLED
  #include "stm32f4xx_hal_pwr.h"
#endif

#ifdef HAL_RNG_MODULE_ENABLED
  #include "stm32f4xx_hal_rng.h"
#endif

#ifdef HAL_UART_MODULE_ENABLED
  #include "stm32f4xx_hal_uart.h"
#endif

/* ########################## 断言配置 ###################################### */
#ifdef USE_FULL_ASSERT
  #define assert_param(expr) ((expr) ? (void)0 : assert_failed((uint8_t *)__FILE__, __LINE__))
  void assert_failed(uint8_t *file, uint32_t line);
#else
  #define assert_param(expr) ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif /* __STM32F4xx_HAL_CONF_H */
