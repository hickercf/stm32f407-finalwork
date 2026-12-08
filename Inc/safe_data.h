/**
  ******************************************************************************
  * @file    safe_data.h
  * @brief   容错数据单元（数据+校验码、三编码物理隔离备份）、堆栈检查与内存清理
  * @note    对应综合实验要求 #2、注意事项 #2 及 RAM/程序存储器规范：
  *          - 每个数据单元包含“编码数据 + CRC校验码”
  *          - 3 份副本采用不同编码（原码 / 反码 / 异或盐编码），并由分散加载脚本
  *            分别安置于 0x2001FC00 / 0x2001FD40 / 0x2001FE80（物理间距 320 字节）
  *          - 提供堆栈哨兵检查与安全内存清理接口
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
    SAFE_RECOVERED = 1,          /*!< 发现 1 份副本或校验码损坏，已表决并原地修复 */
    SAFE_ERR_RANGE = 2,          /*!< 写入值超出合法范围，拒绝写入 */
    SAFE_ERR_PARAM = 3,          /*!< 参数或 ID 非法 */
    SAFE_ERR_FATAL = 4           /*!< 多份副本均损坏（严重数据损坏） */
} SafeDataStatus_t;

/**
  * @brief  检查 NOINIT 物理隔离保留区中的热启动特征字是否有效
  * @retval 1 = 有效（允许热启动恢复），0 = 无效（需执行冷启动初始化）
  */
uint8_t SafeData_IsMagicValid(void);

/**
  * @brief  写入热启动特征字（三编码 + 校验码）
  */
void SafeData_WriteMagic(void);

/**
  * @brief  冷启动时先清理保留区内存，再用默认安全值初始化全部数据单元
  */
void SafeData_InitDefaults(void);

/**
  * @brief  读取受保护的数据单元（独立校验码核对 + 三取二表决 + 自动修复）
  */
SafeDataStatus_t SafeData_Read(SafeDataId_t id, uint32_t *out_val);

/**
  * @brief  写入受保护的数据单元（范围检查 + 三编码写入 + 写后回读校验）
  */
SafeDataStatus_t SafeData_Write(SafeDataId_t id, uint32_t new_val);

/**
  * @brief  巡检全部数据单元（含冗余循环次数判断），自动修复单点翻转
  */
SafeDataStatus_t SafeData_VerifyAll(void);

/**
  * @brief  故障注入测试接口：故意破坏指定数据单元的一份备份，用于演示自动修复
  */
void SafeData_InjectSingleBitFault(SafeDataId_t id, uint8_t bank_idx);

/**
  * @brief  安全内存清理函数（使用 volatile 防止编译器优化消除，用于敏感缓冲清零）
  */
void SafeData_SecureMemZero(volatile void *ptr, uint32_t len);

/**
  * @brief  初始化堆栈哨兵魔数（在启动时调用）
  */
void SafeData_StackGuardInit(void);

/**
  * @brief  周期检查堆栈哨兵是否被踩踏以及当前 MSP 是否在合法 RAM 范围内
  * @retval 1 = 堆栈完好，0 = 疑似栈溢出或内存踩踏
  */
uint8_t SafeData_StackGuardCheck(void);

#ifdef __cplusplus
}
#endif

#endif /* __SAFE_DATA_H */
