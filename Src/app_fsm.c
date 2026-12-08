/**
  ******************************************************************************
  * @file    app_fsm.c
  * @brief   纯内存核心业务逻辑、状态机与非阻塞蜂鸣器实现
  * @note    本文件严禁包含任何 HAL 外设头文件或硬件驱动调用（注意 #7）
  ******************************************************************************
  */

#include "app_fsm.h"
#include "app_config.h"
#include "safe_data.h"
#include "boot_mgr.h"
#include "anti_attack.h"
#include <stdio.h>

/* ======================== 纯内存运行时上下文 ============================== */
typedef struct {
    uint8_t  alarm_silenced;        /*!< 告警人工消音标志 */
    uint8_t  soft_reset_req;        /*!< 请求执行软件热复位标志 */
    uint8_t  immediate_log_req;     /*!< 请求立即打印诊断日志标志 */
    uint8_t  fault_bank_cursor;     /*!< 演示故障注入轮换副本索引 (0->1->2) */
    uint32_t key_beep_until_ms;     /*!< 按键短鸣截止时间戳 */
    uint32_t last_beep_toggle_ms;   /*!< 无源蜂鸣器方波上次翻转时间戳 */
    uint8_t  beep_wave_level;       /*!< 无源蜂鸣器当前方波电平 (0/1) */
    uint32_t last_seg_refresh_ms;   /*!< 上次数码管全量刷新时间戳 */
    uint32_t last_ecc_seen;         /*!< 上次观测到的容错修复计数（用于触发LED提醒） */
    uint32_t ecc_led_until_ms;      /*!< 纠错指示灯闪烁保持截止时间 */
} AppRuntime_t;

static AppRuntime_t s_rt;

/**
  * @brief  将状态枚举转为简短名称字符串
  */
static const char *AppFsm_StateName(AppState_t st)
{
    switch (st)
    {
        case APP_STATE_INIT:   return "INIT";
        case APP_STATE_NORMAL: return "NORMAL";
        case APP_STATE_WARN:   return "WARN";
        case APP_STATE_ALARM:  return "ALARM";
        case APP_STATE_FAULT:  return "FAULT";
        default:               return "ILLEGAL";
    }
}

/**
  * @brief  内部辅助：更新内存中的非阻塞无源蜂鸣器波形电平
  */
static uint8_t AppFsm_UpdateNonBlockingBeep(uint32_t now_ms, AppState_t state)
{
    uint8_t should_sound = 0U;

    /* 1. 优先响应按键短鸣反馈 */
    if ((int32_t)(s_rt.key_beep_until_ms - now_ms) > 0)
    {
        should_sound = 1U;
    }
    else if (s_rt.alarm_silenced == 0U)
    {
        /* 2. 根据系统状态决定鸣叫节奏（完全非阻塞） */
        switch (state)
        {
            case APP_STATE_WARN:
                if ((now_ms % APP_BEEP_WARN_PERIOD_MS) < APP_BEEP_WARN_ON_MS)
                {
                    should_sound = 1U;
                }
                break;

            case APP_STATE_ALARM:
                if ((now_ms % APP_BEEP_ALARM_PERIOD_MS) < APP_BEEP_ALARM_ON_MS)
                {
                    should_sound = 1U;
                }
                break;

            case APP_STATE_FAULT:
                should_sound = 1U; /* 严重故障长鸣 */
                break;

            case APP_STATE_INIT:
            case APP_STATE_NORMAL:
            default:
                should_sound = 0U;
                break;
        }
    }

    /* 3. 发声使能时，每 APP_BEEP_HALF_PERIOD_MS (2ms) 翻转一次产生 250Hz 方波驱动无源蜂鸣器 */
    if (should_sound != 0U)
    {
        if ((now_ms - s_rt.last_beep_toggle_ms) >= APP_BEEP_HALF_PERIOD_MS)
        {
            s_rt.last_beep_toggle_ms = now_ms;
            s_rt.beep_wave_level = (s_rt.beep_wave_level == 0U) ? 1U : 0U;
        }
        return s_rt.beep_wave_level;
    }

    s_rt.beep_wave_level = 0U;
    return 0U;
}

/**
  * @brief  将 4 位毫伏值格式化为 "X.XX" 形式写入 3 位数码管 (如 2150 -> "2.15")
  */
static void AppFsm_PutVolt3(uint8_t *seg, uint8_t pos_left, uint32_t mv)
{
    uint32_t centi_v = mv / 10U; /* 0 ~ 330 */
    uint8_t d0 = (uint8_t)((centi_v / 100U) % 10U);
    uint8_t d1 = (uint8_t)((centi_v / 10U) % 10U);
    uint8_t d2 = (uint8_t)(centi_v % 10U);

    /* ZLG7290 寄存器 0x10 为最右侧数码管，索引 7 为最左侧 */
    seg[pos_left]     = HwIO_CharToSegCode((char)('0' + d0), 1U);
    seg[pos_left - 1] = HwIO_CharToSegCode((char)('0' + d1), 0U);
    seg[pos_left - 2] = HwIO_CharToSegCode((char)('0' + d2), 0U);
}

/**
  * @brief  将无符号整数格式化为 3 位十进制写入数码管
  */
static void AppFsm_PutDec3(uint8_t *seg, uint8_t pos_left, uint32_t val)
{
    if (val > 999U)
    {
        val = 999U;
    }
    seg[pos_left]     = HwIO_CharToSegCode((char)('0' + ((val / 100U) % 10U)), 0U);
    seg[pos_left - 1] = HwIO_CharToSegCode((char)('0' + ((val / 10U) % 10U)), 0U);
    seg[pos_left - 2] = HwIO_CharToSegCode((char)('0' + (val % 10U)), 0U);
}

/* ======================== 对外公开的纯内存业务接口 ======================== */

void AppFsm_Init(void)
{
    uint32_t ecc_cnt = 0U;

    s_rt.alarm_silenced = 0U;
    s_rt.soft_reset_req = 0U;
    s_rt.immediate_log_req = 0U;
    s_rt.fault_bank_cursor = 0U;
    s_rt.key_beep_until_ms = 0U;
    s_rt.last_beep_toggle_ms = 0U;
    s_rt.beep_wave_level = 0U;
    s_rt.last_seg_refresh_ms = 0U;

    (void)SafeData_Read(DATA_ID_ECC_FIX_CNT, &ecc_cnt);
    s_rt.last_ecc_seen = ecc_cnt;
    s_rt.ecc_led_until_ms = 0U;
}

void AppFsm_ProcessInputEvents(const HwInputSnapshot_t *in)
{
    uint32_t alarm_th = APP_DEFAULT_ALARM_MV;
    uint32_t page = 0U;
    uint32_t ch = 0U;

    if (in == (const HwInputSnapshot_t *)0)
    {
        return;
    }

    /* 将 ADC 硬件底噪混入抗攻击软件熵池 */
    AntiAttack_MixEntropy((uint32_t)in->adc_raw_noise);

    if (in->key_event == KEY_EVT_NONE)
    {
        return;
    }

    /* 任意有效按键触发非阻塞短鸣提示 */
    s_rt.key_beep_until_ms = in->now_ms + APP_BEEP_KEY_CLICK_MS;

    switch (in->key_event)
    {
        case KEY_EVT_TH_UP:
            if (SafeData_Read(DATA_ID_ALARM_TH_MV, &alarm_th) != SAFE_ERR_FATAL)
            {
                if (alarm_th + APP_THRESHOLD_STEP_MV <= APP_THRESHOLD_MAX_MV)
                {
                    alarm_th += APP_THRESHOLD_STEP_MV;
                    (void)SafeData_Write(DATA_ID_ALARM_TH_MV, alarm_th);
                    (void)SafeData_Write(DATA_ID_WARN_TH_MV, alarm_th - APP_WARN_OFFSET_MV);
                }
            }
            s_rt.immediate_log_req = 1U;
            break;

        case KEY_EVT_TH_DOWN:
            if (SafeData_Read(DATA_ID_ALARM_TH_MV, &alarm_th) != SAFE_ERR_FATAL)
            {
                if (alarm_th >= (APP_THRESHOLD_MIN_MV + APP_THRESHOLD_STEP_MV))
                {
                    alarm_th -= APP_THRESHOLD_STEP_MV;
                    (void)SafeData_Write(DATA_ID_ALARM_TH_MV, alarm_th);
                    (void)SafeData_Write(DATA_ID_WARN_TH_MV, alarm_th - APP_WARN_OFFSET_MV);
                }
            }
            s_rt.immediate_log_req = 1U;
            break;

        case KEY_EVT_PAGE_NEXT:
            (void)SafeData_Read(DATA_ID_DISPLAY_PAGE, &page);
            page = (page + 1U) % 3U;
            (void)SafeData_Write(DATA_ID_DISPLAY_PAGE, page);
            s_rt.last_seg_refresh_ms = 0U; /* 立即触发数码管刷新 */
            break;

        case KEY_EVT_CH_NEXT:
            (void)SafeData_Read(DATA_ID_ADC_CHANNEL, &ch);
            ch = (ch + 1U) % 4U;
            (void)SafeData_Write(DATA_ID_ADC_CHANNEL, ch);
            s_rt.immediate_log_req = 1U;
            break;

        case KEY_EVT_INJECT_FAULT:
            /* 演示容错设计：故意破坏报警阈值的一份备份副本，下次读取即触发三取二表决并自动修复 */
            SafeData_InjectSingleBitFault(DATA_ID_ALARM_TH_MV, s_rt.fault_bank_cursor);
            s_rt.fault_bank_cursor = (uint8_t)((s_rt.fault_bank_cursor + 1U) % 3U);
            s_rt.immediate_log_req = 1U;
            break;

        case KEY_EVT_WARM_RESET:
            /* 请求软件热复位，演示热启动跳过延时并保留阈值 */
            s_rt.soft_reset_req = 1U;
            break;

        case KEY_EVT_ACK_SILENCE:
            s_rt.alarm_silenced = (s_rt.alarm_silenced == 0U) ? 1U : 0U;
            {
                uint32_t st_val = (uint32_t)APP_STATE_NORMAL;
                if ((SafeData_Read(DATA_ID_APP_STATE, &st_val) != SAFE_ERR_FATAL) &&
                    (st_val == (uint32_t)APP_STATE_FAULT))
                {
                    /* 人工确认尝试从故障降级态恢复 */
                    (void)SafeData_Write(DATA_ID_APP_STATE, (uint32_t)APP_STATE_NORMAL);
                }
            }
            s_rt.immediate_log_req = 1U;
            break;

        case KEY_EVT_STATUS_LOG:
            s_rt.immediate_log_req = 1U;
            break;

        default:
            /* 软件陷阱：非法按键事件安全忽略 */
            break;
    }
}

/**
  * @brief  内部辅助：纯函数状态转移计算（供两次独立计算比对使用，防故障注入）
  */
static AppState_t AppFsm_ComputeNextState(AppState_t cur_state,
                                          uint32_t sample_mv,
                                          uint32_t warn_th,
                                          uint32_t alarm_th)
{
    switch (cur_state)
    {
        case APP_STATE_INIT:
            return APP_STATE_NORMAL;

        case APP_STATE_NORMAL:
            if (sample_mv >= alarm_th)
            {
                return APP_STATE_ALARM;
            }
            if (sample_mv >= warn_th)
            {
                return APP_STATE_WARN;
            }
            return APP_STATE_NORMAL;

        case APP_STATE_WARN:
            if (sample_mv >= alarm_th)
            {
                return APP_STATE_ALARM;
            }
            if ((sample_mv + APP_HYSTERESIS_MV) < warn_th)
            {
                return APP_STATE_NORMAL;
            }
            return APP_STATE_WARN;

        case APP_STATE_ALARM:
            if ((sample_mv + APP_HYSTERESIS_MV) < warn_th)
            {
                return APP_STATE_NORMAL;
            }
            if ((sample_mv + APP_HYSTERESIS_MV) < alarm_th)
            {
                return APP_STATE_WARN;
            }
            return APP_STATE_ALARM;

        case APP_STATE_FAULT:
            return APP_STATE_FAULT;

        default:
            return APP_STATE_FAULT;
    }
}

void AppFsm_StepStateMachine(const HwInputSnapshot_t *in)
{
    uint32_t st_u32 = (uint32_t)APP_STATE_NORMAL;
    uint32_t alarm_th = APP_DEFAULT_ALARM_MV;
    uint32_t warn_th = APP_DEFAULT_WARN_MV;
    uint32_t ch = 0U;
    uint32_t sample_mv;
    AppState_t cur_state;
    AppState_t next_calc_1;
    AppState_t next_calc_2;
    AppState_t next_state;
    uint32_t relay_cmd = 0U;

    if (in == (const HwInputSnapshot_t *)0)
    {
        return;
    }

    /* 读取全部关键受保护数据单元，若发现严重损坏则立即切入安全降级态 */
    if ((SafeData_Read(DATA_ID_APP_STATE, &st_u32) == SAFE_ERR_FATAL) ||
        (SafeData_Read(DATA_ID_ALARM_TH_MV, &alarm_th) == SAFE_ERR_FATAL) ||
        (SafeData_Read(DATA_ID_WARN_TH_MV, &warn_th) == SAFE_ERR_FATAL) ||
        (SafeData_Read(DATA_ID_ADC_CHANNEL, &ch) == SAFE_ERR_FATAL))
    {
        uint32_t fatal_cnt = 0U;
        (void)SafeData_Read(DATA_ID_FATAL_ERR_CNT, &fatal_cnt);
        (void)SafeData_Write(DATA_ID_FATAL_ERR_CNT, fatal_cnt + 1U);
        (void)SafeData_Write(DATA_ID_APP_STATE, (uint32_t)APP_STATE_FAULT);
        (void)SafeData_Write(DATA_ID_RELAY_TARGET, 0U);
        return;
    }

    sample_mv = (uint32_t)in->adc_mv[ch & 0x03U];
    (void)SafeData_Write(DATA_ID_ADC_RAW_MV, sample_mv);

    cur_state = (AppState_t)st_u32;

    /* 多次计算与执行冗余：两次独立计算下一状态并交叉比对，防主动故障注入篡改判决 */
    next_calc_1 = AppFsm_ComputeNextState(cur_state, sample_mv, warn_th, alarm_th);
    AntiAttack_RandomDummyOps();
    next_calc_2 = AppFsm_ComputeNextState(cur_state, sample_mv, warn_th, alarm_th);

    if (next_calc_1 == next_calc_2)
    {
        next_state = next_calc_1;
        if ((next_state == APP_STATE_ALARM) && (cur_state != APP_STATE_ALARM))
        {
            s_rt.alarm_silenced = 0U;
        }
    }
    else
    {
        /* 两次独立计算不一致，判定疑似遭受瞬态干扰/攻击，保持原态不盲目动作 */
        next_state = cur_state;
    }

    /*
     * 抗攻击关键决策保护：
     * 决定是否吸合继电器前执行“双重反码校验 + 随机微抖动”，防止故障注入误动作
     */
    if (AntiAttack_DoubleCheckEqual((uint32_t)next_state, (uint32_t)APP_STATE_ALARM) != 0U)
    {
        relay_cmd = 1U;
    }
    else
    {
        relay_cmd = 0U;
    }

    (void)SafeData_Write(DATA_ID_APP_STATE, (uint32_t)next_state);
    (void)SafeData_Write(DATA_ID_RELAY_TARGET, relay_cmd);
}

void AppFsm_BuildOutputImage(const HwInputSnapshot_t *in, HwOutputImage_t *out)
{
    uint32_t st_u32 = (uint32_t)APP_STATE_NORMAL;
    uint32_t sample_mv = 0U;
    uint32_t alarm_th = APP_DEFAULT_ALARM_MV;
    uint32_t relay_on = 0U;
    uint32_t page = 0U;
    uint32_t cold_cnt = 0U;
    uint32_t warm_cnt = 0U;
    uint32_t ecc_cnt = 0U;
    uint32_t i;
    AppState_t state;

    if ((in == (const HwInputSnapshot_t *)0) || (out == (HwOutputImage_t *)0))
    {
        return;
    }

    (void)SafeData_Read(DATA_ID_APP_STATE, &st_u32);
    (void)SafeData_Read(DATA_ID_ADC_RAW_MV, &sample_mv);
    (void)SafeData_Read(DATA_ID_ALARM_TH_MV, &alarm_th);
    (void)SafeData_Read(DATA_ID_RELAY_TARGET, &relay_on);
    (void)SafeData_Read(DATA_ID_DISPLAY_PAGE, &page);
    (void)SafeData_Read(DATA_ID_COLD_BOOT_CNT, &cold_cnt);
    (void)SafeData_Read(DATA_ID_WARM_BOOT_CNT, &warm_cnt);
    (void)SafeData_Read(DATA_ID_ECC_FIX_CNT, &ecc_cnt);

    state = (AppState_t)st_u32;

    /* 若检测到新的容错自动修复事件，点亮 D4 指示灯 1.5 秒提醒 */
    if (ecc_cnt > s_rt.last_ecc_seen)
    {
        s_rt.last_ecc_seen = ecc_cnt;
        s_rt.ecc_led_until_ms = in->now_ms + 1500U;
    }

    /* 1. 4 路 LED 输出镜像（纯内存计算） */
    out->led_on[0] = ((in->now_ms / 500U) % 2U == 0U) ? 1U : 0U;                        /* D1: 1Hz 运行心跳 */
    out->led_on[1] = (state == APP_STATE_ALARM || state == APP_STATE_FAULT) ? 1U :
                     ((state == APP_STATE_WARN) && ((in->now_ms / 250U) % 2U == 0U)) ? 1U : 0U; /* D2: 预警闪/报警亮 */
    out->led_on[2] = (relay_on != 0U) ? 1U : 0U;                                        /* D3: 继电器动作指示 */
    out->led_on[3] = ((int32_t)(s_rt.ecc_led_until_ms - in->now_ms) > 0) ? 1U :
                     ((BootMgr_GetInfo()->boot_type == BOOT_TYPE_WARM) && (in->now_ms < 2000U)) ? 1U : 0U; /* D4: 容错/热启动指示 */

    /* 2. 继电器输出镜像 */
    out->relay_on = (uint8_t)(relay_on & 0x01U);

    /* 3. 非阻塞蜂鸣器瞬时电平镜像 */
    out->beep_pin_high = AppFsm_UpdateNonBlockingBeep(in->now_ms, state);

    /* 4. 8 位数码管周期全量刷新镜像 */
    if ((s_rt.last_seg_refresh_ms == 0U) ||
        ((in->now_ms - s_rt.last_seg_refresh_ms) >= APP_SEG_REFRESH_PERIOD_MS))
    {
        s_rt.last_seg_refresh_ms = in->now_ms;
        out->force_seg_refresh = 1U;

        for (i = 0U; i < 8U; i++)
        {
            out->seg_digits[i] = HwIO_CharToSegCode(' ', 0U);
        }

        if (page == 0U)
        {
            /* Page 0: [状态码] [采样电压 X.XX] [-] [报警阈值 X.XX]  例如 "1 1.85-2.20" -> "1.85-2.20" */
            AppFsm_PutVolt3(out->seg_digits, 7U, sample_mv);
            out->seg_digits[4] = HwIO_CharToSegCode('-', 0U);
            AppFsm_PutVolt3(out->seg_digits, 3U, alarm_th);
            out->seg_digits[0] = HwIO_CharToSegCode((char)('0' + (uint8_t)state), 0U);
        }
        else if (page == 1U)
        {
            /* Page 1: 启动统计 "C001 H002" (左4位冷启动, 右4位热启动) */
            out->seg_digits[7] = HwIO_CharToSegCode('C', 0U);
            AppFsm_PutDec3(out->seg_digits, 6U, cold_cnt);
            out->seg_digits[3] = HwIO_CharToSegCode('H', 0U);
            AppFsm_PutDec3(out->seg_digits, 2U, warm_cnt);
        }
        else
        {
            /* Page 2: 容错与状态统计 "E003 S001" (左4位自动纠错数, 右4位状态号) */
            out->seg_digits[7] = HwIO_CharToSegCode('E', 0U);
            AppFsm_PutDec3(out->seg_digits, 6U, ecc_cnt);
            out->seg_digits[3] = HwIO_CharToSegCode('S', 0U);
            AppFsm_PutDec3(out->seg_digits, 2U, (uint32_t)state);
        }
    }
    else
    {
        out->force_seg_refresh = 0U;
    }
}

void AppFsm_FormatStatusReport(char *buf, uint32_t buf_size,
                               const HwInputSnapshot_t *in,
                               const char *task_seq)
{
    uint32_t st_u32 = 0U, sample_mv = 0U, alarm_th = 0U, relay = 0U;
    uint32_t ch = 0U, page = 0U, warm = 0U, ecc = 0U, seed = 0U;
    const BootInfo_t *binfo = BootMgr_GetInfo();

    (void)SafeData_Read(DATA_ID_APP_STATE, &st_u32);
    (void)SafeData_Read(DATA_ID_ADC_RAW_MV, &sample_mv);
    (void)SafeData_Read(DATA_ID_ALARM_TH_MV, &alarm_th);
    (void)SafeData_Read(DATA_ID_RELAY_TARGET, &relay);
    (void)SafeData_Read(DATA_ID_ADC_CHANNEL, &ch);
    (void)SafeData_Read(DATA_ID_DISPLAY_PAGE, &page);
    (void)SafeData_Read(DATA_ID_WARM_BOOT_CNT, &warm);
    (void)SafeData_Read(DATA_ID_ECC_FIX_CNT, &ecc);
    (void)SafeData_Read(DATA_ID_LAST_ATTACK_SEED, &seed);

    (void)snprintf(buf, buf_size,
        "[%lu ms] Boot=%s(W=%lu) | CH%lu=%lu mV Th=%lu mV | State=%s Relay=%lu | ECC=%lu FlowErr=%lu | Seq=%s Rand=0x%04lX\r\n",
        (unsigned long)in->now_ms,
        (binfo->boot_type == BOOT_TYPE_WARM) ? "WARM" : "COLD",
        (unsigned long)warm,
        (unsigned long)ch,
        (unsigned long)sample_mv,
        (unsigned long)alarm_th,
        AppFsm_StateName((AppState_t)st_u32),
        (unsigned long)relay,
        (unsigned long)ecc,
        (unsigned long)AntiAttack_GetFlowFaultCount(),
        (task_seq != (const char *)0) ? task_seq : "-",
        (unsigned long)(seed & 0xFFFFUL));
}

uint8_t AppFsm_IsSoftResetRequested(void)
{
    return s_rt.soft_reset_req;
}

uint8_t AppFsm_ConsumeImmediateLogRequest(void)
{
    uint8_t flag = s_rt.immediate_log_req;
    s_rt.immediate_log_req = 0U;
    return flag;
}
