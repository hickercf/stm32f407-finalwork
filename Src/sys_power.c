/**
  ******************************************************************************
  * @file    sys_power.c
  * @brief   休眠躲避干扰（WFI Sleep）与独立看门狗（调试屏蔽）实现
  ******************************************************************************
  */

#include "sys_power.h"
#include "app_config.h"
#include "stm32f4xx_hal.h"

#if (APP_ENABLE_WDT == 1U)
static IWDG_HandleTypeDef s_hiwdg;
#endif

void SysPower_EnterSleep(void)
{
#if (APP_ENABLE_SLEEP_GUARD == 1U)
    /* 进入普通 Sleep 模式，CPU 停止取指以躲避电磁干扰，SysTick 或外设中断立即唤醒 */
    HAL_PWR_EnterSLEEPMode(PWR_MAINREGULATOR_ON, PWR_SLEEPENTRY_WFI);
#else
    __NOP();
#endif
}

void SysPower_SleepDelayMs(uint32_t delay_ms)
{
    uint32_t start_tick = HAL_GetTick();

    while ((HAL_GetTick() - start_tick) < delay_ms)
    {
        SysPower_EnterSleep();
    }
}

void SysPower_WdtInit(void)
{
#if (APP_ENABLE_WDT == 1U)
    /* LSI 约 32kHz，Prescaler=64 -> 500Hz，Reload=1000 -> 约 2.0 秒超时 */
    s_hiwdg.Instance = IWDG;
    s_hiwdg.Init.Prescaler = IWDG_PRESCALER_64;
    s_hiwdg.Init.Reload = 1000U;
    (void)HAL_IWDG_Init(&s_hiwdg);
    (void)HAL_IWDG_Start(&s_hiwdg);
#else
    /* 调试阶段关闭看门狗（符合综合实验要求 #4 与注意事项 #4） */
    __NOP();
#endif
}

void SysPower_WdtFeed(void)
{
#if (APP_ENABLE_WDT == 1U)
    (void)HAL_IWDG_Refresh(&s_hiwdg);
#else
    __NOP();
#endif
}

void SysPower_TriggerSoftReset(void)
{
    /* 触发 Cortex-M4 系统软件复位，复位后 RCC_CSR_SFTRSTF 置位 -> 进入热启动 */
    NVIC_SystemReset();
}
