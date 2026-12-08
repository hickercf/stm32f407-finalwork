/**
  ******************************************************************************
  * @file    anti_attack.h
  * @brief   基于随机化技术的嵌入式抗攻击防护模块
  * @note    对应综合实验要求 #5（添加抗攻击代码（随机））：
  *          1. 优先使用 STM32F407 硬件真随机数 RNG，配合软件熵源无缝回退
  *          2. 随机微延时抖动（抗时序/功耗侧信道分析）
  *          3. 主循环任务随机洗牌调度（打乱固定攻击窗口）
  *          4. 随机伪操作 + 双重反码校验（抗故障注入绕过判定）
  ******************************************************************************
  */

#ifndef __ANTI_ATTACK_H
#define __ANTI_ATTACK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
  * @brief  初始化硬件 RNG 与软件回退熵源
  */
void AntiAttack_Init(void);

/**
  * @brief  向软件回退熵池混入外部物理噪声（如 ADC 最低位与 SysTick）
  * @param  entropy  熵源输入值
  */
void AntiAttack_MixEntropy(uint32_t entropy);

/**
  * @brief  获取 32 位随机数（优先硬件 RNG，失败自动回退软件 xorshift32）
  */
uint32_t AntiAttack_GetRandom32(void);

/**
  * @brief  插入随机微秒级抖动延时（抗时序分析）
  * @param  max_us  最大抖动微秒数（建议 10~80 us，保持系统响应流畅）
  */
void AntiAttack_RandomJitterUs(uint16_t max_us);

/**
  * @brief  执行随机次数的无副作用伪计算（掩盖功耗轨迹）
  */
void AntiAttack_RandomDummyOps(void);

/**
  * @brief  使用 Fisher-Yates 算法随机打乱子任务执行顺序
  * @param  order  任务编号数组
  * @param  count  任务数量
  */
void AntiAttack_ShuffleTasks(uint8_t *order, uint8_t count);

/**
  * @brief  抗故障注入双重反码条件校验（正向比对 + 随机抖动 + 反码复核）
  * @param  a  待比较值 A
  * @param  b  待比较值 B
  * @retval 1 = 两次独立校验均相等；0 = 不相等或疑似遭遇故障注入
  */
uint8_t AntiAttack_DoubleCheckEqual(uint32_t a, uint32_t b);

/**
  * @brief  查询硬件 RNG 是否处于正常工作状态（1=硬件RNG, 0=软件回退）
  */
uint8_t AntiAttack_IsHwRngActive(void);

#ifdef __cplusplus
}
#endif

#endif /* __ANTI_ATTACK_H */
