/**
  ******************************************************************************
  * @file    boot_mgr.c
  * @brief   冷（延时）/热启动判定与保留现场恢复实现
  ******************************************************************************
  */

#include "boot_mgr.h"
#include "safe_data.h"
#include "sys_power.h"
#include "app_config.h"
#include "stm32f4xx_hal.h"

static BootInfo_t s_boot_info;

void BootMgr_InitAndDecide(BootInfo_t *info)
{
    uint32_t csr = RCC->CSR;
    uint8_t is_por_reset;
    uint8_t magic_ok;
    SafeDataStatus_t verify_st;

    /* 立即清除硬件复位标志，避免下次热复位误判为上电复位 */
    __HAL_RCC_CLEAR_RESET_FLAGS();

    is_por_reset = ((csr & (RCC_CSR_PORRSTF | RCC_CSR_BORRSTF)) != 0U) ? 1U : 0U;
    magic_ok = SafeData_IsMagicValid();
    verify_st = (magic_ok != 0U) ? SafeData_VerifyAll() : SAFE_ERR_FATAL;

    s_boot_info.rcc_csr_raw = csr;
    s_boot_info.magic_valid = magic_ok;
    s_boot_info.data_intact = (verify_st != SAFE_ERR_FATAL) ? 1U : 0U;

    if ((is_por_reset == 0U) && (magic_ok != 0U) && (verify_st != SAFE_ERR_FATAL))
    {
        /* ======================== 热启动路径 ======================== */
        uint32_t warm_cnt = 0U;
        s_boot_info.boot_type = BOOT_TYPE_WARM;

        /* 热启动跳过冷启动延时，直接恢复原有阈值与运行状态并累计热启动次数 */
        if (SafeData_Read(DATA_ID_WARM_BOOT_CNT, &warm_cnt) != SAFE_ERR_FATAL)
        {
            if (warm_cnt < 9999U)
            {
                warm_cnt++;
            }
            (void)SafeData_Write(DATA_ID_WARM_BOOT_CNT, warm_cnt);
        }
    }
    else
    {
        /* ======================== 冷启动路径 ======================== */
        s_boot_info.boot_type = BOOT_TYPE_COLD;

        /* 满足要求 #3 与注意事项 #3/#10：冷启动执行休眠稳定延时，等待电源和外设稳定 */
        SysPower_SleepDelayMs(APP_COLD_BOOT_DELAY_MS);

        /* 用默认安全参数初始化所有三模冗余数据单元并写入热启动魔数 */
        SafeData_InitDefaults();
        (void)SafeData_Write(DATA_ID_COLD_BOOT_CNT, 1U);
        (void)SafeData_Write(DATA_ID_WARM_BOOT_CNT, 0U);
    }

    if (info != (BootInfo_t *)0)
    {
        *info = s_boot_info;
    }
}

const char *BootMgr_GetResetReasonStr(uint32_t rcc_csr)
{
    if ((rcc_csr & RCC_CSR_WDGRSTF) != 0U)
    {
        return "IWDG_RESET";
    }
    if ((rcc_csr & RCC_CSR_WWDGRSTF) != 0U)
    {
        return "WWDG_RESET";
    }
    if ((rcc_csr & RCC_CSR_SFTRSTF) != 0U)
    {
        return "SOFT_RESET";
    }
    if ((rcc_csr & (RCC_CSR_PORRSTF | RCC_CSR_BORRSTF)) != 0U)
    {
        return "POR_BOR_RESET";
    }
    if ((rcc_csr & RCC_CSR_PADRSTF) != 0U)
    {
        return "EXT_PIN_RESET";
    }
    if ((rcc_csr & RCC_CSR_LPWRRSTF) != 0U)
    {
        return "LPWR_RESET";
    }
    return "UNKNOWN_RESET";
}

const BootInfo_t *BootMgr_GetInfo(void)
{
    return &s_boot_info;
}
