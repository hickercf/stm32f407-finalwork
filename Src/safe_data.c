/**
  ******************************************************************************
  * @file    safe_data.c
  * @brief   容错数据单元与三模冗余(TMR)读写、表决与自动修复实现
  ******************************************************************************
  */

#include "safe_data.h"
#include "app_config.h"

/* 热启动魔数常量（高汉明距离，降低随机上电误匹配概率） */
#define BOOT_MAGIC_PATTERN             0x5A3C96A5UL

/* NOINIT 保留区属性：配合 FinalWork.sct 的 RW_NOINIT UNINIT 段，热复位不清零 */
#define NOINIT_ATTR                    __attribute__((section(".bss.noinit"), zero_init))

/** @brief 每个数据单元的合法值范围与冷启动默认安全值配置表 */
typedef struct {
    uint32_t min_val;
    uint32_t max_val;
    uint32_t default_val;
} SafeDataMeta_t;

static const SafeDataMeta_t s_data_meta[DATA_ID_MAX] = {
    /* DATA_ID_APP_STATE        */ { 0U,                    4U,                    1U },
    /* DATA_ID_ADC_RAW_MV       */ { APP_ADC_MIN_MV,        APP_ADC_MAX_MV,        0U },
    /* DATA_ID_ALARM_TH_MV      */ { APP_THRESHOLD_MIN_MV,  APP_THRESHOLD_MAX_MV,  APP_DEFAULT_ALARM_MV },
    /* DATA_ID_WARN_TH_MV       */ { 100U,                  APP_THRESHOLD_MAX_MV,  APP_DEFAULT_WARN_MV },
    /* DATA_ID_RELAY_TARGET     */ { 0U,                    1U,                    0U },
    /* DATA_ID_DISPLAY_PAGE     */ { 0U,                    2U,                    0U },
    /* DATA_ID_ADC_CHANNEL      */ { 0U,                    3U,                    0U },
    /* DATA_ID_COLD_BOOT_CNT    */ { 0U,                    9999U,                 1U },
    /* DATA_ID_WARM_BOOT_CNT    */ { 0U,                    9999U,                 0U },
    /* DATA_ID_ECC_FIX_CNT      */ { 0U,                    9999U,                 0U },
    /* DATA_ID_FATAL_ERR_CNT    */ { 0U,                    9999U,                 0U },
    /* DATA_ID_LAST_ATTACK_SEED */ { 0U,                    0xFFFFFFFFUL,          0U }
};

/*
 * 三份分散存储的数据副本（均位于 UNINIT 保留 RAM 区）
 * 中间插入隔离魔数，降低局部突发性内存越界同时破坏三份副本的概率。
 */
static uint32_t s_boot_magic_a NOINIT_ATTR;
static uint32_t s_bank_a[DATA_ID_MAX] NOINIT_ATTR;

static uint32_t s_boot_magic_b NOINIT_ATTR;
static uint32_t s_bank_b[DATA_ID_MAX] NOINIT_ATTR;

static uint32_t s_boot_magic_c_inv NOINIT_ATTR;
static uint32_t s_bank_c_inv[DATA_ID_MAX] NOINIT_ATTR;

/**
  * @brief  内部三取二表决辅助函数
  */
static SafeDataStatus_t SafeData_Vote3(uint32_t a, uint32_t b, uint32_t c_inv, uint32_t *voted_out)
{
    uint32_t c = ~c_inv;

    if ((a == b) && (b == c))
    {
        *voted_out = a;
        return SAFE_OK;
    }
    if (a == b)
    {
        *voted_out = a;
        return SAFE_RECOVERED;
    }
    if (a == c)
    {
        *voted_out = a;
        return SAFE_RECOVERED;
    }
    if (b == c)
    {
        *voted_out = b;
        return SAFE_RECOVERED;
    }

    return SAFE_ERR_FATAL;
}

uint8_t SafeData_IsMagicValid(void)
{
    uint32_t voted = 0U;
    SafeDataStatus_t st = SafeData_Vote3(s_boot_magic_a, s_boot_magic_b, s_boot_magic_c_inv, &voted);

    if ((st == SAFE_OK || st == SAFE_RECOVERED) && (voted == BOOT_MAGIC_PATTERN))
    {
        if (st == SAFE_RECOVERED)
        {
            /* 魔数出现单份翻转时自动修复 */
            SafeData_WriteMagic();
        }
        return 1U;
    }
    return 0U;
}

void SafeData_WriteMagic(void)
{
    s_boot_magic_a = BOOT_MAGIC_PATTERN;
    s_boot_magic_b = BOOT_MAGIC_PATTERN;
    s_boot_magic_c_inv = ~BOOT_MAGIC_PATTERN;
}

void SafeData_InitDefaults(void)
{
    uint32_t i;
    for (i = 0U; i < (uint32_t)DATA_ID_MAX; i++)
    {
        uint32_t def_v = s_data_meta[i].default_val;
        s_bank_a[i] = def_v;
        s_bank_b[i] = def_v;
        s_bank_c_inv[i] = ~def_v;
    }
    SafeData_WriteMagic();
}

SafeDataStatus_t SafeData_Read(SafeDataId_t id, uint32_t *out_val)
{
    uint32_t voted = 0U;
    SafeDataStatus_t st;

    if ((id >= DATA_ID_MAX) || (out_val == (uint32_t *)0))
    {
        return SAFE_ERR_PARAM;
    }

    st = SafeData_Vote3(s_bank_a[id], s_bank_b[id], s_bank_c_inv[id], &voted);

    if (st == SAFE_OK)
    {
        /* 额外范围安全检查：防止三份同时被非法写入越界值 */
        if ((voted < s_data_meta[id].min_val) || (voted > s_data_meta[id].max_val))
        {
            *out_val = s_data_meta[id].default_val;
            return SAFE_ERR_FATAL;
        }
        *out_val = voted;
        return SAFE_OK;
    }
    else if (st == SAFE_RECOVERED)
    {
        /* 合法性复核后自动原地修复损坏的副本 */
        if ((voted < s_data_meta[id].min_val) || (voted > s_data_meta[id].max_val))
        {
            *out_val = s_data_meta[id].default_val;
            return SAFE_ERR_FATAL;
        }

        s_bank_a[id] = voted;
        s_bank_b[id] = voted;
        s_bank_c_inv[id] = ~voted;
        *out_val = voted;

        /* 非递归递增容错自动修复次数 */
        if (id != DATA_ID_ECC_FIX_CNT)
        {
            uint32_t fix_cnt = 0U;
            if (SafeData_Vote3(s_bank_a[DATA_ID_ECC_FIX_CNT],
                               s_bank_b[DATA_ID_ECC_FIX_CNT],
                               s_bank_c_inv[DATA_ID_ECC_FIX_CNT],
                               &fix_cnt) != SAFE_ERR_FATAL)
            {
                if (fix_cnt < s_data_meta[DATA_ID_ECC_FIX_CNT].max_val)
                {
                    fix_cnt++;
                }
                s_bank_a[DATA_ID_ECC_FIX_CNT] = fix_cnt;
                s_bank_b[DATA_ID_ECC_FIX_CNT] = fix_cnt;
                s_bank_c_inv[DATA_ID_ECC_FIX_CNT] = ~fix_cnt;
            }
        }
        return SAFE_RECOVERED;
    }
    else
    {
        /* 三份副本全部不一致：返回默认安全值并由上层触发安全降级 */
        *out_val = s_data_meta[id].default_val;
        return SAFE_ERR_FATAL;
    }
}

SafeDataStatus_t SafeData_Write(SafeDataId_t id, uint32_t new_val)
{
    uint32_t verify_val = 0U;

    if (id >= DATA_ID_MAX)
    {
        return SAFE_ERR_PARAM;
    }

    if ((new_val < s_data_meta[id].min_val) || (new_val > s_data_meta[id].max_val))
    {
        return SAFE_ERR_RANGE;
    }

    /* 依次写入三份分散副本 */
    s_bank_a[id] = new_val;
    s_bank_b[id] = new_val;
    s_bank_c_inv[id] = ~new_val;

    /* 写后回读校验，防止写入瞬间受干扰 */
    if ((SafeData_Vote3(s_bank_a[id], s_bank_b[id], s_bank_c_inv[id], &verify_val) == SAFE_OK) &&
        (verify_val == new_val))
    {
        return SAFE_OK;
    }

    return SAFE_ERR_FATAL;
}

SafeDataStatus_t SafeData_VerifyAll(void)
{
    uint32_t i;
    uint32_t tmp = 0U;
    SafeDataStatus_t overall = SAFE_OK;

    for (i = 0U; i < (uint32_t)DATA_ID_MAX; i++)
    {
        SafeDataStatus_t st = SafeData_Read((SafeDataId_t)i, &tmp);
        if (st == SAFE_ERR_FATAL)
        {
            return SAFE_ERR_FATAL;
        }
        if (st == SAFE_RECOVERED)
        {
            overall = SAFE_RECOVERED;
        }
    }
    return overall;
}

void SafeData_InjectSingleBitFault(SafeDataId_t id, uint8_t bank_idx)
{
    if (id >= DATA_ID_MAX)
    {
        return;
    }

    switch (bank_idx % 3U)
    {
        case 0U:
            s_bank_a[id] ^= 0x00000055UL;
            break;
        case 1U:
            s_bank_b[id] ^= 0x000000AAUL;
            break;
        default:
            s_bank_c_inv[id] ^= 0x00000033UL;
            break;
    }
}
