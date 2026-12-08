/**
  ******************************************************************************
  * @file    app_config.h
  * @brief   综合实验全局配置参数与功能开关
  ******************************************************************************
  */

#ifndef __APP_CONFIG_H
#define __APP_CONFIG_H

#include <stdint.h>

/* ======================== 调试与可靠性总开关 ============================== */

/**
  * @brief 看门狗使能开关
  *        0 = 调试阶段屏蔽看门狗（符合综合实验要求 #4 与注意事项 #4）
  *        1 = 启用独立看门狗 IWDG（约 2 秒超时，用于演示 WDT 触发热启动）
  */
#define APP_ENABLE_WDT                 0U

/**
  * @brief 抗攻击随机化开关（1 = 启用随机延时、随机任务序与双重反码校验）
  */
#define APP_ENABLE_ANTI_ATTACK         1U

/**
  * @brief 休眠躲避干扰开关（1 = 空闲与延时期间调用 __WFI() 进入 Sleep 模式）
  */
#define APP_ENABLE_SLEEP_GUARD         1U

/* ======================== 启动与定时参数 ================================== */

#define APP_COLD_BOOT_DELAY_MS         500U   /*!< 冷启动稳定延时 (ms) */
#define APP_MAIN_TICK_PERIOD_MS        10U    /*!< 主循环基础节拍周期 (ms) */
#define APP_CONFIG_REFRESH_PERIOD_MS   500U   /*!< 配置寄存器周期刷新间隔 (ms) */
#define APP_LOG_REPORT_PERIOD_MS       1000U  /*!< 串口周期状态日志间隔 (ms) */
#define APP_SEG_REFRESH_PERIOD_MS      100U   /*!< 数码管全量刷新间隔 (ms) */

/* ======================== 阈值与滤波参数 (单位: mV) ======================= */

#define APP_ADC_MIN_MV                 0U
#define APP_ADC_MAX_MV                 3300U
#define APP_DEFAULT_WARN_MV            1500U  /*!< 默认预警阈值 1.50 V */
#define APP_DEFAULT_ALARM_MV           2200U  /*!< 默认报警阈值 2.20 V */
#define APP_THRESHOLD_MIN_MV           500U   /*!< 报警阈值允许下限 */
#define APP_THRESHOLD_MAX_MV           3100U  /*!< 报警阈值允许上限 */
#define APP_THRESHOLD_STEP_MV          50U    /*!< 按键单次调节步进 50 mV */
#define APP_HYSTERESIS_MV              50U    /*!< 状态机防抖动回差 50 mV */
#define APP_WARN_OFFSET_MV             400U   /*!< 预警阈值 = 报警阈值 - 400 mV */

/* ======================== 非阻塞蜂鸣器参数 ================================ */

#define APP_BEEP_HALF_PERIOD_MS        2U     /*!< 无源蜂鸣器方波半周期 2ms (250Hz) */
#define APP_BEEP_KEY_CLICK_MS          60U    /*!< 按键提示音持续时长 */
#define APP_BEEP_WARN_ON_MS            120U   /*!< 预警模式响铃时长 */
#define APP_BEEP_WARN_PERIOD_MS        1000U  /*!< 预警模式周期 */
#define APP_BEEP_ALARM_ON_MS           150U   /*!< 报警模式响铃时长 */
#define APP_BEEP_ALARM_PERIOD_MS       300U   /*!< 报警模式周期 */

/* ======================== 硬件通信参数 ==================================== */

#define APP_ZLG7290_ADDR_WRITE         0x70U
#define APP_ZLG7290_ADDR_READ          0x71U
#define APP_ZLG7290_REG_KEY            0x01U
#define APP_ZLG7290_REG_DP0            0x10U
#define APP_I2C_TIMEOUT_MS             15U    /*!< I2C 超时保护，绝不死等 */
#define APP_I2C_MAX_RETRY              2U     /*!< I2C 有限次重试 */

#endif /* __APP_CONFIG_H */
