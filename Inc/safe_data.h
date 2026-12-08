/**
  ******************************************************************************
  * @file    safe_data.h
  * @brief   容错数据单元及三模冗余(TMR)读写与自动修复接口
  * @note    对应综合实验要求 #2 与注意事项 #2：
  *          - 所有关键运行数据存放在 NOINIT 保留区（支持热启动现场恢复）
  *          - 每个数据单元保存 3 份分散副本（A 原码、B 原码、C 反码）
  *          - 读函数执行三取二表决并自动修复单份损坏副本
  *          - 写函数执行合法范围校验、三份同步写入与回读校验
  ******************************************************************************
  */

#ifndef __SAFE_DATA_H
#define __SAFE_DATA_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 受保护的容错数据单元编号 */
typedef enum {
    DATA_ID_APP_STATE = 0,       /*!< 系统状态机当前状态 (AppState_t) */
    DATA_ID_ADC_RAW_MV,          /*!< 滤波后的主通道采样电压 (mV) */
    DATA_ID_ALARM_TH_MV,         /*!< 报警上限阈值 (mV) */
    DATA_ID_WARN_TH_MV,          /*!< 预警阈值 (mV) */
    DATA_ID_RELAY_TARGET,        /*!< 继电器目标输出状态 (0=断, 1=合) */
    DATA_ID_DISPLAY_PAGE,        /*!< 数码管当前显示页面 (0~2) */
    DATA_ID_ADC_CHANNEL,         /*!< 当前监控的 ADC3 通道索引 (0~3) */
    DATA_ID_COLD_BOOT_CNT,       /*!< 冷启动次数 */
    DATA_ID_WARM_BOOT_CNT,       /*!< 热启动累计次数 */
    DATA_ID_ECC_FIX_CNT,         /*!< 容错三取二自动修复累计次数 */
    DATA_ID_FATAL_ERR_CNT,       /*!< 严重容错故障次数 */
    DATA_ID_LAST_ATTACK_SEED,    /*!< 最近一次抗攻击随机特征值（供串口观测） */
    DATA_ID_MAX
} SafeDataId_t;

/** @brief 安全数据读写操作返回码 */
typedef enum {
    SAFE_OK = 0,                 /*!< 三份完全一致 / 写入校验通过 */
    SAFE_RECOVERED = 1,          /*!< 发现 1 份副本损坏，已三取二表决并原地修复 */
    SAFE_ERR_RANGE = 2,          /*!< 写入值超出合法范围，拒绝写入 */
    SAFE_ERR_PARAM = 3,          /*!< 参数或 ID 非法 */
    SAFE_ERR_FATAL = 4           /*!< 三份副本均不一致（严重数据损坏） */
} SafeDataStatus_t;

/**
  * @brief  检查 NOINIT 保留区中的热启动魔数是否有效（三模冗余校验）
  * @retval 1 = 有效（允许热启动恢复），0 = 无效（需执行冷启动初始化）
  */
uint8_t SafeData_IsMagicValid(void);

/**
  * @brief  写入热启动魔数（冷启动初始化完成后调用）
  */
void SafeData_WriteMagic(void);

/**
  * @brief  冷启动时用默认安全值初始化全部数据单元
  */
void SafeData_InitDefaults(void);

/**
  * @brief  读取受保护的数据单元（三取二表决 + 自动修复损坏副本）
  * @param  id       数据单元编号
  * @param  out_val  输出表决结果指针
  * @retval SafeDataStatus_t
  */
SafeDataStatus_t SafeData_Read(SafeDataId_t id, uint32_t *out_val);

/**
  * @brief  写入受保护的数据单元（合法范围检查 + 三副本写入 + 回读校验）
  * @param  id       数据单元编号
  * @param  new_val  待写入值
  * @retval SafeDataStatus_t
  */
SafeDataStatus_t SafeData_Write(SafeDataId_t id, uint32_t new_val);

/**
  * @brief  巡检全部数据单元，统计并尝试自动修复单点翻转
  * @retval SAFE_OK / SAFE_RECOVERED / SAFE_ERR_FATAL
  */
SafeDataStatus_t SafeData_VerifyAll(void);

/**
  * @brief  故障注入测试接口：故意破坏指定数据单元的一份备份，用于演示自动修复
  * @param  id        目标数据单元
  * @param  bank_idx  破坏哪一份副本 (0=BankA, 1=BankB, 2=BankC_Inv)
  */
void SafeData_InjectSingleBitFault(SafeDataId_t id, uint8_t bank_idx);

#ifdef __cplusplus
}
#endif

#endif /* __SAFE_DATA_H */
