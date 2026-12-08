/**
  ******************************************************************************
  * @file    main.c
  * @brief   嵌入式系统综合实验主程序
  * @note    完整覆盖课程全部可靠性与抗攻击设计要点：
  *          1. 内部时钟源 HSI (16MHz -> PLL 168MHz / 48MHz RNG)，防外部晶振攻击
  *          2. 冷（500ms WFI 休眠延时）/ 热启动（RCC->CSR + 物理隔离 NOINIT 特征字）
  *          3. RAM 三编码物理隔离备份（原码/反码/异或盐 + CRC8 校验码）与内存清理
  *          4. 堆栈哨兵检查 + 前序代码/入口出口/执行队列检查 + 冗余循环次数判断 + NOP 陷阱
  *          5. 软硬件复合 RNG + 随机任务洗牌 + 随机微抖动 + 多次计算 + 双重反码校验
  *          6. 严格单一硬件收口（hw_io）、纯内存处理（app_fsm）、无只执行一次代码、非阻塞蜂鸣器、WFI 休眠、WDT 调试屏蔽、Level 0 编译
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
    SUBTASK_SAFE_AUDIT     = 3,  /*!< 三编码隔离数据单元全量巡检与堆栈检查 */
    SUBTASK_OUTPUT_REFRESH = 4,  /*!< 统一硬件输出全量刷新 */
    SUBTASK_COUNT          = 5
} SubTaskId_t;

#define FLOW_BIT_CONFIG    (1UL << 0U)
#define FLOW_BIT_INPUT     (1UL << 1U)
#define FLOW_BIT_FSM       (1UL << 2U)
#define FLOW_BIT_AUDIT     (1UL << 3U)
#define FLOW_BIT_OUTPUT    (1UL << 4U)
#define FLOW_MASK_ALL      (FLOW_BIT_CONFIG | FLOW_BIT_INPUT | FLOW_BIT_FSM | FLOW_BIT_AUDIT | FLOW_BIT_OUTPUT)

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

    /* 1. 底层 HAL、Sleep 调试时钟保持与内部 HSI (168MHz / 48MHz RNG) 时钟配置 */
    HAL_Init();
    HAL_DBGMCU_EnableDBGSleepMode();
    SystemClock_Config();

    /* 2. 初始化堆栈哨兵 + 冷（带休眠延时）/ 热启动判定与安全数据初始化/恢复 */
    SafeData_StackGuardInit();
    BootMgr_InitAndDecide(&boot_info);

    /* 3. 建立统一硬件通道、初始化软硬件复合 RNG 与纯内存业务上下文 */
    HwIO_Init();
    AntiAttack_Init();
    AppFsm_Init();

    /* 4. 看门狗初始化（默认 APP_ENABLE_WDT==0，调试阶段屏蔽） */
    SysPower_WdtInit();

    /* 5. 输出启动诊断横幅 */
    PrintBootBanner(&boot_info);

    /* 6. 高可靠主循环：前序执行流检查 + 随机化调度 + 周期刷新 + WFI 休眠躲避干扰 */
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
        uint8_t exec_guard = 0U;
        uint32_t now_ms;

        /* 启动本周期控制流监测并随机洗牌任务顺序 */
        AntiAttack_FlowBeginCycle();
        AntiAttack_ShuffleTasks(task_order, SUBTASK_COUNT);
        for (idx = 0U; idx < SUBTASK_COUNT; idx++)
        {
            seq_str[idx] = (char)('0' + task_order[idx]);
        }
        seq_str[SUBTASK_COUNT] = '\0';

        /* 写入软硬件复合 RNG 最新随机特征值供观测 */
        (void)SafeData_Write(DATA_ID_LAST_ATTACK_SEED, AntiAttack_GetRandom32());

        /* 按随机顺序执行各独立子任务（每项带入口/出口标记与 NOP 陷阱） */
        for (idx = 0U; idx < SUBTASK_COUNT; idx++)
        {
            ANTI_ATTACK_NOP_TRAP();
            switch ((SubTaskId_t)task_order[idx])
            {
                case SUBTASK_CONFIG_REFRESH:
                    if (AntiAttack_FlowCheckEntry(FLOW_BIT_CONFIG, 0U) != 0U)
                    {
                        now_ms = HAL_GetTick();
                        if ((last_cfg_refresh_ms == 0U) ||
                            ((now_ms - last_cfg_refresh_ms) >= APP_CONFIG_REFRESH_PERIOD_MS))
                        {
                            last_cfg_refresh_ms = now_ms;
                            HwIO_ConfigRefresh();
                        }
                        AntiAttack_FlowMarkExit(FLOW_BIT_CONFIG);
                    }
                    break;

                case SUBTASK_INPUT_SAMPLE:
                    if (AntiAttack_FlowCheckEntry(FLOW_BIT_INPUT, 0U) != 0U)
                    {
                        HwIO_InputReadAll(&input_snap);
                        AntiAttack_FlowMarkExit(FLOW_BIT_INPUT);
                    }
                    break;

                case SUBTASK_FSM_LOGIC:
                    if (AntiAttack_FlowCheckEntry(FLOW_BIT_FSM, 0U) != 0U)
                    {
                        AntiAttack_RandomJitterUs(20U);
                        AppFsm_ProcessInputEvents(&input_snap);
                        AppFsm_StepStateMachine(&input_snap);
                        AppFsm_BuildOutputImage(&input_snap, &output_img);
                        AntiAttack_FlowMarkExit(FLOW_BIT_FSM);
                    }
                    break;

                case SUBTASK_SAFE_AUDIT:
                    if (AntiAttack_FlowCheckEntry(FLOW_BIT_AUDIT, 0U) != 0U)
                    {
                        /* 全量巡检三编码物理隔离数据单元 + 堆栈哨兵检查 */
                        if ((SafeData_VerifyAll() == SAFE_ERR_FATAL) ||
                            (SafeData_StackGuardCheck() == 0U))
                        {
                            (void)SafeData_Write(DATA_ID_APP_STATE, (uint32_t)APP_STATE_FAULT);
                            (void)SafeData_Write(DATA_ID_RELAY_TARGET, 0U);
                        }
                        AntiAttack_RandomDummyOps();
                        AntiAttack_FlowMarkExit(FLOW_BIT_AUDIT);
                    }
                    break;

                case SUBTASK_OUTPUT_REFRESH:
                    if (AntiAttack_FlowCheckEntry(FLOW_BIT_OUTPUT, 0U) != 0U)
                    {
                        HwIO_OutputRefreshAll(&output_img);
                        AntiAttack_FlowMarkExit(FLOW_BIT_OUTPUT);
                    }
                    break;

                default:
                    /* 软件陷阱：非法任务编号 */
                    ANTI_ATTACK_NOP_TRAP();
                    break;
            }
            exec_guard++;
        }

        /* 冗余循环次数判断 + 执行队列完整性检查（防故障注入跳过子任务） */
        if ((exec_guard != SUBTASK_COUNT) || (AntiAttack_FlowVerifyQueue(FLOW_MASK_ALL) == 0U))
        {
            (void)SafeData_Write(DATA_ID_APP_STATE, (uint32_t)APP_STATE_FAULT);
            (void)SafeData_Write(DATA_ID_RELAY_TARGET, 0U);
        }

        /* 响应软件热复位演示请求 */
        if (AppFsm_IsSoftResetRequested() != 0U)
        {
            HwIO_LogPrint("\r\n>>> [DEMO] Triggering Software Reset -> Expect WARM BOOT without delay...\r\n");
            SysPower_SleepDelayMs(30U);
            SysPower_TriggerSoftReset();
        }

        /* 周期或按键触发串口诊断日志输出，并在用后清理敏感临时缓冲区 */
        now_ms = HAL_GetTick();
        if ((AppFsm_ConsumeImmediateLogRequest() != 0U) ||
            ((now_ms - last_log_ms) >= APP_LOG_REPORT_PERIOD_MS))
        {
            last_log_ms = now_ms;
            AppFsm_FormatStatusReport(log_buf, sizeof(log_buf), &input_snap, seq_str);
            HwIO_LogPrint(log_buf);
            SafeData_SecureMemZero(log_buf, (uint32_t)sizeof(log_buf));
        }

        /* 看门狗喂狗（调试屏蔽时为空操作） */
        SysPower_WdtFeed();

        /* 休眠躲避干扰和攻击：进入 Sleep 模式，等待 SysTick 或外设中断唤醒 */
        SysPower_EnterSleep();
    }
}

/**
  * @brief  内部时钟源配置：HSI 16MHz -> PLL SYSCLK=168MHz, PLL48CLK=48MHz (硬件 RNG 必需)
  * @note   采用内部时钟源 HSI 可抵御外部晶振停振或引脚时钟毛刺攻击
  */
static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc_init = { 0 };
    RCC_ClkInitTypeDef clk_init = { 0 };

    __PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    osc_init.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    osc_init.HSIState = RCC_HSI_ON;
    osc_init.HSICalibrationValue = 16U;
    osc_init.PLL.PLLState = RCC_PLL_ON;
    osc_init.PLL.PLLSource = RCC_PLLSOURCE_HSI;
    osc_init.PLL.PLLM = 16U;             /* 16 MHz / 16 = 1 MHz VCO 输入 */
    osc_init.PLL.PLLN = 336U;            /* 1 MHz * 336 = 336 MHz VCO 输出 */
    osc_init.PLL.PLLP = RCC_PLLP_DIV2;   /* 336 / 2 = 168 MHz SYSCLK */
    osc_init.PLL.PLLQ = 7U;              /* 336 / 7 =  48 MHz PLL48CLK (硬件 RNG) */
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
    HwIO_LogPrint("  STM32F407 High-Reliability Control System (FinalWork V2)\r\n");
    HwIO_LogPrint("============================================================\r\n");

    (void)snprintf(buf, sizeof(buf),
        "  Boot Mode : %s (Reason: %s, CSR=0x%08lX)\r\n"
        "  NOINIT    : 3-Enc Spaced(320B) Magic=%u Intact=%u Warm=%lu ECC=%lu\r\n"
        "  Config    : Clk=HSI_168MHz, Opt=-O0, WDT=%s, SleepWFI=%s, RNG=%s\r\n"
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
        (AntiAttack_IsHwRngActive() != 0U) ? "HW+SW_HYBRID" : "SW_FALLBACK",
        (unsigned long)alarm_th,
        (unsigned int)APP_HYSTERESIS_MV);
    HwIO_LogPrint(buf);
    SafeData_SecureMemZero(buf, (uint32_t)sizeof(buf));

    HwIO_LogPrint("  Keys/UART : [1/+]Th+  [2/-]Th-  [3/p]Page  [4/c]ADC_CH\r\n");
    HwIO_LogPrint("              [5/f]InjectFault  [6/r]WarmReset  [*/a]Silence  [#/s]Log\r\n");
    HwIO_LogPrint("============================================================\r\n");
}
