/**
  ******************************************************************************
  * @file    safe_data.c
  * @brief   容错数据单元（数据+校验码、三编码物理隔离备份）、堆栈检查与内存清理实现
  ******************************************************************************
  */

#include "safe_data.h"
#include "app_config.h"
#include "stm32f4xx.h"

/* 热启动特征字与 BankC 异或编码盐值（高汉明距离） */
#define BOOT_MAGIC_PATTERN             0x5A3C96A5UL
#define BANK_C_XOR_SALT                0xA55A3CC3UL
#define CELL_CHECK_SALT                0xC3A55A3CUL
#define STACK_CANARY_PATTERN           0x55AA33CCUL

/* 三个物理空间隔离的 UNINIT 段属性（对应 FinalWork.sct，间距 320 字节） */
#define NOINIT_A_ATTR                  __attribute__((section(".bss.noinit_a"), zero_init))
#define NOINIT_B_ATTR                  __attribute__((section(".bss.noinit_b"), zero_init))
#define NOINIT_C_ATTR                  __attribute__((section(".bss.noinit_c"), zero_init))

/** @brief 单个受保护数据存储单元：数据 + 校验码 */
typedef struct {
    uint32_t data;                     /*!< 编码后的数据 */
    uint32_t check;                    /*!< 数据对应的 CRC8 + 反码混合校验字 */
} SafeDataCell_t;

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
 * 三份多编码、物理空间隔离存储的保留区副本：
 * - Bank A (0x2001FC00): 原码编码
 * - Bank B (0x2001FD40): 按位取反编码 (~val)
 * - Bank C (0x2001FE80): 异或盐值编码 (val ^ BANK_C_XOR_SALT)
 */
static SafeDataCell_t s_magic_a NOINIT_A_ATTR;
static SafeDataCell_t s_bank_a[DATA_ID_MAX] NOINIT_A_ATTR;

static SafeDataCell_t s_magic_b NOINIT_B_ATTR;
static SafeDataCell_t s_bank_b[DATA_ID_MAX] NOINIT_B_ATTR;

static SafeDataCell_t s_magic_c NOINIT_C_ATTR;
static SafeDataCell_t s_bank_c[DATA_ID_MAX] NOINIT_C_ATTR;

/* 堆栈/内存边界哨兵区（用于检测异常越界或踩踏） */
static volatile uint32_t s_stack_canary[4];

/**
  * @brief  计算 32 位数据的轻量 CRC8-ATM (多项式 0x07)
  */
static uint8_t SafeData_CalcCrc8(uint32_t val)
{
    uint8_t crc = 0xFFU;
    uint8_t byte_idx;
    uint8_t bit_idx;

    for (byte_idx = 0U; byte_idx < 4U; byte_idx++)
    {
        crc ^= (uint8_t)((val >> (byte_idx * 8U)) & 0xFFU);
        for (bit_idx = 0U; bit_idx < 8U; bit_idx++)
        {
            if ((crc & 0x80U) != 0U)
            {
                crc = (uint8_t)((crc << 1U) ^ 0x07U);
            }
            else
            {
                crc = (uint8_t)(crc << 1U);
            }
        }
    }
    return crc;
}

/**
  * @brief  为指定通道的编码数据生成校验字（含 CRC8 + 索引盐值 + 反码混合）
  */
static uint32_t SafeData_MakeCheck(uint32_t encoded_data, uint8_t bank_tag)
{
    uint32_t crc = (uint32_t)SafeData_CalcCrc8(encoded_data ^ ((uint32_t)bank_tag * 0x11111111UL));
    return ((~encoded_data) ^ CELL_CHECK_SALT ^ (crc << 24U) ^ crc);
}

/**
  * @brief  写入三编码物理隔离副本
  */
static void SafeData_WriteCellTriple(SafeDataCell_t *ca, SafeDataCell_t *cb, SafeDataCell_t *cc, uint32_t raw_val)
{
    uint32_t enc_a = raw_val;
    uint32_t enc_b = ~raw_val;
    uint32_t enc_c = raw_val ^ BANK_C_XOR_SALT;

    ca->data  = enc_a;
    ca->check = SafeData_MakeCheck(enc_a, 1U);

    cb->data  = enc_b;
    cb->check = SafeData_MakeCheck(enc_b, 2U);

    cc->data  = enc_c;
    cc->check = SafeData_MakeCheck(enc_c, 3U);
}

/**
  * @brief  三编码 + 独立校验码表决（先验校验码，再三取二表决）
  */
static SafeDataStatus_t SafeData_VoteCellTriple(const SafeDataCell_t *ca,
                                                const SafeDataCell_t *cb,
                                                const SafeDataCell_t *cc,
                                                uint32_t *voted_out)
{
    uint8_t ok_a = (ca->check == SafeData_MakeCheck(ca->data, 1U)) ? 1U : 0U;
    uint8_t ok_b = (cb->check == SafeData_MakeCheck(cb->data, 2U)) ? 1U : 0U;
    uint8_t ok_c = (cc->check == SafeData_MakeCheck(cc->data, 3U)) ? 1U : 0U;

    uint32_t va = ca->data;
    uint32_t vb = ~cb->data;
    uint32_t vc = cc->data ^ BANK_C_XOR_SALT;

    /* 三份校验码均通过且解码一致 -> 完美正常 */
    if ((ok_a != 0U) && (ok_b != 0U) && (ok_c != 0U) && (va == vb) && (vb == vc))
    {
        *voted_out = va;
        return SAFE_OK;
    }

    /* 任意两份校验码通过且解码一致 -> 可信表决并触发自动修复 */
    if ((ok_a != 0U) && (ok_b != 0U) && (va == vb))
    {
        *voted_out = va;
        return SAFE_RECOVERED;
    }
    if ((ok_a != 0U) && (ok_c != 0U) && (va == vc))
    {
        *voted_out = va;
        return SAFE_RECOVERED;
    }
    if ((ok_b != 0U) && (ok_c != 0U) && (vb == vc))
    {
        *voted_out = vb;
        return SAFE_RECOVERED;
    }

    /* 若仅有一份校验码完整通过（其余两份被独立破坏），也可由唯一通过校验码的副本恢复 */
    if ((ok_a != 0U) && (ok_b == 0U) && (ok_c == 0U))
    {
        *voted_out = va;
        return SAFE_RECOVERED;
    }
    if ((ok_b != 0U) && (ok_a == 0U) && (ok_c == 0U))
    {
        *voted_out = vb;
        return SAFE_RECOVERED;
    }
    if ((ok_c != 0U) && (ok_a == 0U) && (ok_b == 0U))
    {
        *voted_out = vc;
        return SAFE_RECOVERED;
    }

    return SAFE_ERR_FATAL;
}

/* ======================== 对外公开接口实现 ================================ */

void SafeData_SecureMemZero(volatile void *ptr, uint32_t len)
{
    volatile uint8_t *p = (volatile uint8_t *)ptr;
    uint32_t i;

    if (p == (volatile uint8_t *)0)
    {
        return;
    }

    for (i = 0U; i < len; i++)
    {
        p[i] = 0U;
    }
}

uint8_t SafeData_IsMagicValid(void)
{
    uint32_t voted = 0U;
    SafeDataStatus_t st = SafeData_VoteCellTriple(&s_magic_a, &s_magic_b, &s_magic_c, &voted);

    if (((st == SAFE_OK) || (st == SAFE_RECOVERED)) && (voted == BOOT_MAGIC_PATTERN))
    {
        if (st == SAFE_RECOVERED)
        {
            SafeData_WriteMagic();
        }
        return 1U;
    }
    return 0U;
}

void SafeData_WriteMagic(void)
{
    SafeData_WriteCellTriple(&s_magic_a, &s_magic_b, &s_magic_c, BOOT_MAGIC_PATTERN);
}

void SafeData_InitDefaults(void)
{
    uint32_t i;
    uint32_t loop_guard = 0U;

    /* 冷启动先执行保留区内存清理（消除上电随机脏数据残留） */
    SafeData_SecureMemZero(&s_bank_a[0], (uint32_t)sizeof(s_bank_a));
    SafeData_SecureMemZero(&s_bank_b[0], (uint32_t)sizeof(s_bank_b));
    SafeData_SecureMemZero(&s_bank_c[0], (uint32_t)sizeof(s_bank_c));

    for (i = 0U; i < (uint32_t)DATA_ID_MAX; i++)
    {
        SafeData_WriteCellTriple(&s_bank_a[i], &s_bank_b[i], &s_bank_c[i], s_data_meta[i].default_val);
        loop_guard++;
    }

    /* 冗余循环次数判断：若循环未完整执行则重新初始化 */
    if ((i != (uint32_t)DATA_ID_MAX) || (loop_guard != (uint32_t)DATA_ID_MAX))
    {
        for (i = 0U; i < (uint32_t)DATA_ID_MAX; i++)
        {
            SafeData_WriteCellTriple(&s_bank_a[i], &s_bank_b[i], &s_bank_c[i], s_data_meta[i].default_val);
        }
    }

    SafeData_WriteMagic();
}

SafeDataStatus_t SafeData_Read(SafeDataId_t id, uint32_t *out_val)
{
    uint32_t voted = 0U;
    SafeDataStatus_t st;

    /* 参数入口检查 */
    if ((id >= DATA_ID_MAX) || (out_val == (uint32_t *)0))
    {
        return SAFE_ERR_PARAM;
    }

    st = SafeData_VoteCellTriple(&s_bank_a[id], &s_bank_b[id], &s_bank_c[id], &voted);

    /* 参数出口范围复核 */
    if ((st == SAFE_OK) || (st == SAFE_RECOVERED))
    {
        if ((voted < s_data_meta[id].min_val) || (voted > s_data_meta[id].max_val))
        {
            *out_val = s_data_meta[id].default_val;
            return SAFE_ERR_FATAL;
        }
        *out_val = voted;

        if (st == SAFE_RECOVERED)
        {
            /* 自动原地修复三份多编码隔离副本 */
            SafeData_WriteCellTriple(&s_bank_a[id], &s_bank_b[id], &s_bank_c[id], voted);

            /* 非递归递增容错自动修复次数 */
            if (id != DATA_ID_ECC_FIX_CNT)
            {
                uint32_t fix_cnt = 0U;
                if (SafeData_VoteCellTriple(&s_bank_a[DATA_ID_ECC_FIX_CNT],
                                            &s_bank_b[DATA_ID_ECC_FIX_CNT],
                                            &s_bank_c[DATA_ID_ECC_FIX_CNT],
                                            &fix_cnt) != SAFE_ERR_FATAL)
                {
                    if (fix_cnt < s_data_meta[DATA_ID_ECC_FIX_CNT].max_val)
                    {
                        fix_cnt++;
                    }
                    SafeData_WriteCellTriple(&s_bank_a[DATA_ID_ECC_FIX_CNT],
                                             &s_bank_b[DATA_ID_ECC_FIX_CNT],
                                             &s_bank_c[DATA_ID_ECC_FIX_CNT],
                                             fix_cnt);
                }
            }
        }
        return st;
    }

    *out_val = s_data_meta[id].default_val;
    return SAFE_ERR_FATAL;
}

SafeDataStatus_t SafeData_Write(SafeDataId_t id, uint32_t new_val)
{
    uint32_t verify_val = 0U;

    /* 参数入口检查 */
    if (id >= DATA_ID_MAX)
    {
        return SAFE_ERR_PARAM;
    }
    if ((new_val < s_data_meta[id].min_val) || (new_val > s_data_meta[id].max_val))
    {
        return SAFE_ERR_RANGE;
    }

    SafeData_WriteCellTriple(&s_bank_a[id], &s_bank_b[id], &s_bank_c[id], new_val);

    /* 写入数据后校验（回读三副本并确认校验码与数值均一致） */
    if ((SafeData_VoteCellTriple(&s_bank_a[id], &s_bank_b[id], &s_bank_c[id], &verify_val) == SAFE_OK) &&
        (verify_val == new_val))
    {
        return SAFE_OK;
    }

    return SAFE_ERR_FATAL;
}

SafeDataStatus_t SafeData_VerifyAll(void)
{
    uint32_t i;
    uint32_t loop_guard = 0U;
    uint32_t tmp = 0U;
    SafeDataStatus_t overall = SAFE_OK;

    for (i = 0U; i < (uint32_t)DATA_ID_MAX; i++)
    {
        SafeDataStatus_t st = SafeData_Read((SafeDataId_t)i, &tmp);
        loop_guard++;
        if (st == SAFE_ERR_FATAL)
        {
            return SAFE_ERR_FATAL;
        }
        if (st == SAFE_RECOVERED)
        {
            overall = SAFE_RECOVERED;
        }
    }

    /* 冗余循环次数判断：防止故障注入提前跳出巡检循环 */
    if ((i != (uint32_t)DATA_ID_MAX) || (loop_guard != (uint32_t)DATA_ID_MAX))
    {
        return SAFE_ERR_FATAL;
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
            s_bank_a[id].data ^= 0x00000055UL;
            break;
        case 1U:
            s_bank_b[id].data ^= 0x000000AAUL;
            break;
        default:
            s_bank_c[id].data ^= 0x00000033UL;
            break;
    }
}

void SafeData_StackGuardInit(void)
{
    uint32_t i;
    for (i = 0U; i < 4U; i++)
    {
        s_stack_canary[i] = STACK_CANARY_PATTERN ^ (i * 0x11111111UL);
    }
}

uint8_t SafeData_StackGuardCheck(void)
{
    uint32_t i;
    uint32_t msp = __get_MSP();

    /* 1. 检查主栈指针 MSP 是否位于合法的常规 SRAM 区间 (0x20000000 ~ 0x2001FC00) */
    if ((msp < 0x20000000UL) || (msp > 0x2001FC00UL))
    {
        return 0U;
    }

    /* 2. 检查哨兵魔数是否被异常踩踏 */
    for (i = 0U; i < 4U; i++)
    {
        if (s_stack_canary[i] != (STACK_CANARY_PATTERN ^ (i * 0x11111111UL)))
        {
            return 0U;
        }
    }
    return 1U;
}
