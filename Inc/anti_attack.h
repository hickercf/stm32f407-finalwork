/**
  ******************************************************************************
  * @file    anti_attack.h
  * @brief   基于随机化与控制流完整性的嵌入式抗攻击防护模块
  * @note    覆盖 PPT 全部抗干扰/抗攻击对策：
  *          1. 软硬件复合 RNG（硬件 RNG ^ 软件 xorshift32 复合输出）
  *          2. 随机微延时抖动 + 随机伪操作（防被动侧信道分析）
  *          3. 主循环任务随机洗牌调度（Fisher-Yates）
  *          4. 双重反码校验（防主动故障注入绕过判定）
  *          5. 前序代码检查 / 代码入口出口与执行队列检查（Control Flow Integrity）
  *          6. 关键位置 NOP 陷阱（指令冗余与跑飞捕获）
  ******************************************************************************
  */

#ifndef __ANTI_ATTACK_H
#define __ANTI_ATTACK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 关键位置 NOP 指令冗余陷阱（防止 PC 跑飞落入多字节指令中间） */
#define ANTI_ATTACK_NOP_TRAP()  do { __NOP(); __NOP(); __NOP(); } while (0)

/** @brief 初始化软硬件复合 RNG 与控制流监测状态 */
void AntiAttack_Init(void);

/** @brief 向软件熵池混入外部物理噪声（ADC 底噪 + SysTick） */
void AntiAttack_MixEntropy(uint32_t entropy);

/** @brief 获取 32 位软硬件复合随机数（HW_RNG ^ SW_XORSHIFT32） */
uint32_t AntiAttack_GetRandom32(void);

/** @brief 插入随机微秒级抖动延时（抗时序/功耗分析） */
void AntiAttack_RandomJitterUs(uint16_t max_us);

/** @brief 执行随机次数的无副作用伪计算（掩盖功耗轨迹） */
void AntiAttack_RandomDummyOps(void);

/** @brief 使用 Fisher-Yates 算法随机打乱子任务执行顺序（含冗余循环次数检查） */
void AntiAttack_ShuffleTasks(uint8_t *order, uint8_t count);

/** @brief 抗故障注入双重反码条件校验（正向比对 + 随机抖动 + 反码复核） */
uint8_t AntiAttack_DoubleCheckEqual(uint32_t a, uint32_t b);

/** @brief 查询硬件 RNG 是否处于工作状态（1=软硬件复合, 0=纯软件回退） */
uint8_t AntiAttack_IsHwRngActive(void);

/* ======================== 前序代码 / 入口出口 / 执行队列检查 ============== */

/** @brief 重置本周期执行队列位图 */
void AntiAttack_FlowBeginCycle(void);

/**
  * @brief  函数入口与前序代码检查：确认所有前序依赖步骤均已完成且本步未重复非法重入
  * @param  step_bit            当前步骤位掩码
  * @param  required_prev_mask  必须已完成的前序步骤掩码（0 表示无前置依赖）
  * @retval 1 = 入口检查通过，0 = 疑似非法跳转/跳过前序代码
  */
uint8_t AntiAttack_FlowCheckEntry(uint32_t step_bit, uint32_t required_prev_mask);

/** @brief 函数出口登记：标记本步骤已正常完成 */
void AntiAttack_FlowMarkExit(uint32_t step_bit);

/**
  * @brief  周期末尾执行队列完整性检查：确认所有核心步骤均已真实执行
  * @param  expected_mask  本周期期望完成的全量步骤掩码
  * @retval 1 = 队列完整，0 = 存在步骤被跳过或非法篡改
  */
uint8_t AntiAttack_FlowVerifyQueue(uint32_t expected_mask);

/** @brief 获取累计检测到的控制流异常次数 */
uint32_t AntiAttack_GetFlowFaultCount(void);

#ifdef __cplusplus
}
#endif

#endif /* __ANTI_ATTACK_H */
