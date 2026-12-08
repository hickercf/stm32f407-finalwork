/**
  ******************************************************************************
  * @file    sys_power.h
  * @brief   休眠躲避干扰（WFI Sleep）与独立看门狗（调试屏蔽）封装模块
  * @note    对应综合实验要求 #4 与注意事项 #4、#10
  ******************************************************************************
  */

#ifndef __SYS_POWER_H
#define __SYS_POWER_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
  * @brief  让 CPU 进入 Sleep 休眠模式（由 SysTick 或外设中断唤醒），缩短取指窗口躲避干扰
  */
void SysPower_EnterSleep(void);

/**
  * @brief  带休眠躲避干扰的毫秒级延时函数（替代纯忙等延时）
  * @param  delay_ms  延时时长 (ms)
  */
void SysPower_SleepDelayMs(uint32_t delay_ms);

/**
  * @brief  初始化独立看门狗 IWDG（当 APP_ENABLE_WDT==0 时调试屏蔽）
  */
void SysPower_WdtInit(void);

/**
  * @brief  看门狗喂狗（当 APP_ENABLE_WDT==0 时为空操作）
  */
void SysPower_WdtFeed(void);

/**
  * @brief  主动触发软件热复位（用于现场演示热启动无延时恢复）
  */
void SysPower_TriggerSoftReset(void);

#ifdef __cplusplus
}
#endif

#endif /* __SYS_POWER_H */
