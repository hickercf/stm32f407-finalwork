/**
  ******************************************************************************
  * @file    boot_mgr.h
  * @brief   冷启动（带休眠延时）与热启动（保留现场）管理模块
  * @note    对应综合实验要求 #3 与注意事项 #3
  ******************************************************************************
  */

#ifndef __BOOT_MGR_H
#define __BOOT_MGR_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 启动类型枚举 */
typedef enum {
    BOOT_TYPE_COLD = 0,          /*!< 冷启动：上电复位或保留区失效，需延时稳定并初始化 */
    BOOT_TYPE_WARM = 1           /*!< 热启动：非上电复位且保留区完好，跳过延时恢复现场 */
} BootType_t;

/** @brief 启动诊断信息结构体 */
typedef struct {
    BootType_t boot_type;        /*!< 判定结果：冷/热启动 */
    uint32_t   rcc_csr_raw;      /*!< 复位前捕获的 RCC->CSR 寄存器原始值 */
    uint8_t    magic_valid;      /*!< NOINIT 魔数是否有效 */
    uint8_t    data_intact;      /*!< 数据单元巡检是否完好 */
} BootInfo_t;

/**
  * @brief  执行冷/热启动判定、冷启动休眠延时与安全数据初始化/恢复
  * @param  info  输出本次启动诊断信息
  */
void BootMgr_InitAndDecide(BootInfo_t *info);

/**
  * @brief  获取复位原因可读字符串（用于串口日志打印）
  * @param  rcc_csr  捕获的 RCC->CSR 原始值
  * @retval 描述字符串
  */
const char *BootMgr_GetResetReasonStr(uint32_t rcc_csr);

/**
  * @brief  获取最近一次启动的诊断信息只读指针
  */
const BootInfo_t *BootMgr_GetInfo(void);

#ifdef __cplusplus
}
#endif

#endif /* __BOOT_MGR_H */
