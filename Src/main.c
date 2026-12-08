/**
  ******************************************************************************
  * @file    main.c
  * @brief   嵌入式系统综合实验主程序
  * @note    系统特性总览：
  *          1. 功能与状态机：ADC3 滤波采集 + ZLG7290 按键/数码管 + 非阻塞蜂鸣器 + 继电器 + LED + 串口
  *          2. 容错数据单元：三模冗余(TMR) + 反码分散存储 + 读取自动修复
  *          3. 冷/热启动：RCC->CSR + NOINIT 保留区；冷启动休眠延时 500ms，热启动秒级恢复现场
  *          4. 抗干扰：配置周期刷新 + 输入中值均值滤波 + 输出全量刷新 + WFI 休眠躲避干扰 + WDT(调试屏蔽)
  *          5. 抗攻击：硬件 RNG + 随机任务调度洗牌 + 随机微抖动 + 双重反码校验
  *          6. 架构规范：HAL 编译开关裁剪、Level 0 编译、纯内存处理、单一硬件收口、无“只执行一次”代码
  ******************************************************************************
  */

#include "stm32f4xx_hal.h"
#include "app_config.h"
#include "safe_data.h"
#include "boot_mgr.h"
#include "sys_power.h"
#include "anti_attack.h"
#include "hw_io.h"
#include "app_fsm.h"
#include <stdio.h>

/* 主循环内参与随机调度洗牌的独立子任务编号 */
typedef enum {
    SUBTASK_CONFIG_REFRESH = 0,  /*!< 周期配置刷新（消除只执行一次代码） */
    SUBTASK_INPUT_SAMPLE   = 1,  /*!< 统一硬件输入采集与滤波 */
    SUBTASK_FSM_LOGIC      = 2,  /*!< 纯内存状态机与按键逻辑处理 */
    SUBTASK_SAFE_AUDIT     = 3,  /*!< 三模冗余数据单元全量巡检与自动修复 */
    SUBTASK_OUTPUT_REFRESH = 4,  /*!< 统一硬件输出全量刷新 */
    SUBTASK_COUNT          = 5
} SubTaskId_t;

static void SystemClock_Config(void);
static void PrintBootBanner(const BootInfo_t *boot_info);

int main(void)
{
    BootInfo_t boot_info;
    HwInputSnapshot_t input_snap = { 0 };
    HwOutputImage_t output_img = { 0 };
    uint32_t last_cfg_refresh_ms = 0U;
    uint32_t last_log_ms = 0U;
    char log_buf[192];

    /* 1. 底层 HAL 与 168MHz / 48MHz(RNG) 系统时钟配置 */
    HAL_Init();
    /* 允许 Sleep(__WFI) 休眠模式下保持 SWD 调试连接，便于在线单步调试与内存观测 */
    HAL_DBGMCU_EnableDBGSleepMode();
    SystemClock_Config();

    /* 2. 冷（带休眠延时）/ 热启动判定与安全数据初始化/恢复 */
    BootMgr_InitAndDecide(&boot_info);

    /* 3. 建立统一硬件通道、初始化抗攻击熵源与纯内存业务上下文 */
    HwIO_Init();
    AntiAttack_Init();
    AppFsm_Init();

    /* 4. 看门狗初始化（默认 APP_ENABLE_WDT==0，调试阶段屏蔽） */
    SysPower_WdtInit();

    /* 5. 输出启动诊断横幅（便于冷/热启动对比验证与实验记录） */
    PrintBootBanner(&boot_info);

    /* 6. 高可靠主循环：随机化任务调度 + 周期配置/输出刷新 + WFI 休眠躲避干扰 */
    while (1)
    {
        uint8_t task_order[SUBTASK_COUNT] = {
            SUBTASK_CONFIG_REFRESH,
            SUBTASK_INPUT_SAMPLE,
            SUBTASK_FSM_LOGIC,
            SUBTASK_SAFE_AUDIT,
            SUBTASK_OUTPUT_REFRESH
        };
        char seq_str[SUBTASK_COUNT + 1U];
        uint8_t idx;
        uint32_t now_ms;

        /* 抗攻击：随机打乱本周期子任务执行顺序，破坏固定攻击时间窗口 */
        AntiAttack_ShuffleTasks(task_order, SUBTASK_COUNT);
        for (idx = 0U; idx < SUBTASK_COUNT; idx++)
        {
            seq_str[idx] = (char)('0' + task_order[idx]);
        }
        seq_str[SUBTASK_COUNT] = '\0';

        /* 记录本次随机种子特征供串口观测 */
        (void)SafeData_Write(DATA_ID_LAST_ATTACK_SEED, AntiAttack_GetRandom32());

        /* 按随机顺序执行各独立子任务 */
        for (idx = 0U; idx < SUBTASK_COUNT; idx++)
        {
            switch ((SubTaskId_t)task_order[idx])
            {
                case SUBTASK_CONFIG_REFRESH:
                    now_ms = HAL_GetTick();
                    if ((last_cfg_refresh_ms == 0U) ||
                        ((now_ms - last_cfg_refresh_ms) >= APP_CONFIG_REFRESH_PERIOD_MS))
                    {
                        last_cfg_refresh_ms = now_ms;
                        HwIO_ConfigRefresh();
                    }
                    break;

                case SUBTASK_INPUT_SAMPLE:
                    HwIO_InputReadAll(&input_snap);
                    break;

                case SUBTASK_FSM_LOGIC:
                    AntiAttack_RandomJitterUs(20U);
                    AppFsm_ProcessInputEvents(&input_snap);
                    AppFsm_StepStateMachine(&input_snap);
                    AppFsm_BuildOutputImage(&input_snap, &output_img);
                    break;

                case SUBTASK_SAFE_AUDIT:
                    /* 周期巡检全部三模冗余数据单元，自动修复潜伏的单点位翻转 */
                    (void)SafeData_VerifyAll();
                    AntiAttack_RandomDummyOps();
                    break;

                case SUBTASK_OUTPUT_REFRESH:
                    HwIO_OutputRefreshAll(&output_img);
                    break;

                default:
                    /* 软件陷阱：非法任务编号安全跳过 */
                    break;
            }
        }

        /* 响应软件热复位演示请求 */
        if (AppFsm_IsSoftResetRequested() != 0U)
        {
            HwIO_LogPrint("\r\n>>> [DEMO] Triggering Software Reset -> Expect WARM BOOT without delay...\r\n");
            SysPower_SleepDelayMs(30U);
            SysPower_TriggerSoftReset();
        }

        /* 周期或按键触发串口诊断日志输出 */
        now_ms = HAL_GetTick();
        if ((AppFsm_ConsumeImmediateLogRequest() != 0U) ||
            ((now_ms - last_log_ms) >= APP_LOG_REPORT_PERIOD_MS))
        {
            last_log_ms = now_ms;
            AppFsm_FormatStatusReport(log_buf, sizeof(log_buf), &input_snap, seq_str);
            HwIO_LogPrint(log_buf);
        }

        /* 看门狗喂狗（调试屏蔽时为空操作） */
        SysPower_WdtFeed();

        /* 休眠躲避干扰：进入 Sleep 模式，等待 1ms SysTick 或外设中断唤醒 */
        SysPower_EnterSleep();
    }
}

/**
  * @brief  系统时钟配置：HSE 25MHz -> PLL SYSCLK=168MHz, PLL48CLK=48MHz (供硬件 RNG 使用)
  */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc_init = { 0 };
    RCC_ClkInitTypeDef clk_init = { 0 };

    __PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    osc_init.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc_init.HSEState = RCC_HSE_ON;
    osc_init.PLL.PLLState = RCC_PLL_ON;
    osc_init.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc_init.PLL.PLLM = 25U;
    osc_init.PLL.PLLN = 336U;
    osc_init.PLL.PLLP = RCC_PLLP_DIV2;   /* 336 / 2 = 168 MHz SYSCLK */
    osc_init.PLL.PLLQ = 7U;              /* 336 / 7 =  48 MHz PLL48CLK (硬件 RNG 必需) */
    (void)HAL_RCC_OscConfig(&osc_init);

    clk_init.ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                         RCC_CLOCKTYPE_PCLK1  | RCC_CLOCKTYPE_PCLK2;
    clk_init.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk_init.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk_init.APB1CLKDivider = RCC_HCLK_DIV4;
    clk_init.APB2CLKDivider = RCC_HCLK_DIV2;
    (void)HAL_RCC_ClockConfig(&clk_init, FLASH_LATENCY_5);

    HAL_SYSTICK_Config(HAL_RCC_GetHCLKFreq() / 1000U);
    HAL_SYSTICK_CLKSourceConfig(SYSTICK_CLKSOURCE_HCLK);
    HAL_NVIC_SetPriority(SysTick_IRQn, 0, 0);
}

/**
  * @brief  启动横幅打印：汇总冷/热启动、复位源、保护开关与按键操作指南
  */
static void PrintBootBanner(const BootInfo_t *boot_info)
{
    char buf[256];
    uint32_t alarm_th = 0U, warm_cnt = 0U, ecc_cnt = 0U;

    (void)SafeData_Read(DATA_ID_ALARM_TH_MV, &alarm_th);
    (void)SafeData_Read(DATA_ID_WARM_BOOT_CNT, &warm_cnt);
    (void)SafeData_Read(DATA_ID_ECC_FIX_CNT, &ecc_cnt);

    HwIO_LogPrint("\r\n============================================================\r\n");
    HwIO_LogPrint("  STM32F407 High-Reliability Control System (FinalWork)\r\n");
    HwIO_LogPrint("============================================================\r\n");

    (void)snprintf(buf, sizeof(buf),
        "  Boot Mode : %s (Reason: %s, CSR=0x%08lX)\r\n"
        "  NOINIT    : Magic=%u, DataIntact=%u, WarmCnt=%lu, ECC_Fix=%lu\r\n"
        "  Config    : Opt=Level0(-O0), WDT=%s, SleepWFI=%s, RNG=%s\r\n"
        "  Threshold : Alarm=%lu mV (Hysteresis=%u mV)\r\n",
        (boot_info->boot_type == BOOT_TYPE_WARM) ? "WARM BOOT (Fast Recover)" : "COLD BOOT (500ms Sleep Delay)",
        BootMgr_GetResetReasonStr(boot_info->rcc_csr_raw),
        (unsigned long)boot_info->rcc_csr_raw,
        (unsigned int)boot_info->magic_valid,
        (unsigned int)boot_info->data_intact,
        (unsigned long)warm_cnt,
        (unsigned long)ecc_cnt,
        (APP_ENABLE_WDT != 0U) ? "ON" : "OFF(Debug)",
        (APP_ENABLE_SLEEP_GUARD != 0U) ? "ON" : "OFF",
        (AntiAttack_IsHwRngActive() != 0U) ? "HW_RNG" : "SW_FALLBACK",
        (unsigned long)alarm_th,
        (unsigned int)APP_HYSTERESIS_MV);
    HwIO_LogPrint(buf);

    HwIO_LogPrint("  Keys/UART : [1/+]Th+  [2/-]Th-  [3/p]Page  [4/c]ADC_CH\r\n");
    HwIO_LogPrint("              [5/f]InjectFault  [6/r]WarmReset  [*/a]Silence  [#/s]Log\r\n");
    HwIO_LogPrint("============================================================\r\n");
}
