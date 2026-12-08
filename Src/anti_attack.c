/**
  ******************************************************************************
  * @file    anti_attack.c
  * @brief   软硬件复合 RNG、随机化抗攻击与控制流/前序检查实现
  ******************************************************************************
  */

#include "anti_attack.h"
#include "app_config.h"
#include "stm32f4xx_hal.h"

static RNG_HandleTypeDef s_hrng;
static uint8_t  s_hw_rng_ready = 0U;
static uint32_t s_sw_prng_state = 0xA5C35A3CUL;

/* 控制流执行队列双备份（原码 + 反码），防攻击者直接改写单份流程标志 */
static volatile uint32_t s_flow_mask = 0U;
static volatile uint32_t s_flow_mask_inv = 0xFFFFFFFFUL;
static uint32_t s_flow_fault_cnt = 0U;

/** @brief 防止编译器优化掉伪操作与抖动循环的易失累加器 */
static volatile uint32_t s_dummy_sink = 0U;

/** @brief 软件 xorshift32 步进 */
static uint32_t AntiAttack_StepSwPrng(void)
{
    uint32_t x = s_sw_prng_state ^ SysTick->VAL;
    if (x == 0U)
    {
        x = 0xCAFEBABEUL;
    }
    x ^= (x << 13U);
    x ^= (x >> 17U);
    x ^= (x << 5U);
    s_sw_prng_state = x;
    return x;
}

void AntiAttack_Init(void)
{
    uint32_t first_rand = 0U;

    s_flow_mask = 0U;
    s_flow_mask_inv = 0xFFFFFFFFUL;
    s_flow_fault_cnt = 0U;

    /* 用芯片唯一 ID 与 SysTick 混合初始化软件熵池 */
    s_sw_prng_state ^= HAL_GetTick();
    s_sw_prng_state ^= *(const volatile uint32_t *)0x1FFF7A10UL;
    if (s_sw_prng_state == 0U)
    {
        s_sw_prng_state = 0x13579BDFUL;
    }

    /* 启动 STM32F407 片上硬件真随机数发生器 (PLL48CLK = 48MHz) */
    s_hrng.Instance = RNG;
    if (HAL_RNG_Init(&s_hrng) == HAL_OK)
    {
        if (HAL_RNG_GenerateRandomNumber(&s_hrng, &first_rand) == HAL_OK)
        {
            s_hw_rng_ready = 1U;
            s_sw_prng_state ^= first_rand;
            return;
        }
    }

    s_hw_rng_ready = 0U;
}

void AntiAttack_MixEntropy(uint32_t entropy)
{
    s_sw_prng_state ^= (entropy ^ (HAL_GetTick() << 7U) ^ SysTick->VAL);
    if (s_sw_prng_state == 0U)
    {
        s_sw_prng_state = 0x2468ACE1UL;
    }
}

uint32_t AntiAttack_GetRandom32(void)
{
    uint32_t sw_val = AntiAttack_StepSwPrng();
    uint32_t hw_val = 0U;

    if (s_hw_rng_ready != 0U)
    {
        if (HAL_RNG_GenerateRandomNumber(&s_hrng, &hw_val) == HAL_OK)
        {
            /* 真正的软硬件复合 RNG：硬件真随机数与软件熵池异或复合输出 */
            s_sw_prng_state ^= hw_val;
            return (hw_val ^ sw_val);
        }
    }

    return sw_val;
}

void AntiAttack_RandomJitterUs(uint16_t max_us)
{
#if (APP_ENABLE_ANTI_ATTACK == 1U)
    uint32_t jitter_us;
    uint32_t loops;

    if (max_us == 0U)
    {
        return;
    }

    jitter_us = (AntiAttack_GetRandom32() % (uint32_t)max_us) + 1U;
    loops = jitter_us * 28U;
    while (loops-- > 0U)
    {
        s_dummy_sink ^= loops;
    }
#else
    (void)max_us;
#endif
}

void AntiAttack_RandomDummyOps(void)
{
#if (APP_ENABLE_ANTI_ATTACK == 1U)
    uint32_t r = AntiAttack_GetRandom32();
    uint32_t count = (r & 0x0FU) + 4U;
    uint32_t acc = r ^ 0x5A5A5A5AUL;

    while (count-- > 0U)
    {
        acc = (acc << 3U) ^ (acc >> 5U) ^ (count * 0x9E3779B9UL);
    }
    s_dummy_sink = acc;
#endif
}

void AntiAttack_ShuffleTasks(uint8_t *order, uint8_t count)
{
#if (APP_ENABLE_ANTI_ATTACK == 1U)
    uint8_t i;
    uint8_t loop_guard = 0U;

    if ((order == (uint8_t *)0) || (count <= 1U))
    {
        return;
    }

    for (i = (uint8_t)(count - 1U); i > 0U; i--)
    {
        uint8_t j = (uint8_t)(AntiAttack_GetRandom32() % (uint32_t)(i + 1U));
        uint8_t tmp = order[i];
        order[i] = order[j];
        order[j] = tmp;
        loop_guard++;
    }

    /* 冗余循环次数判断：若循环被故障注入提前跳出，记录控制流异常 */
    if (loop_guard != (uint8_t)(count - 1U))
    {
        s_flow_fault_cnt++;
    }
#else
    (void)order;
    (void)count;
#endif
}

uint8_t AntiAttack_DoubleCheckEqual(uint32_t a, uint32_t b)
{
    ANTI_ATTACK_NOP_TRAP();
    if (a != b)
    {
        return 0U;
    }

#if (APP_ENABLE_ANTI_ATTACK == 1U)
    AntiAttack_RandomJitterUs(15U);
    AntiAttack_RandomDummyOps();
#endif

    ANTI_ATTACK_NOP_TRAP();
    if ((~a) != (~b))
    {
        return 0U;
    }

    return 1U;
}

uint8_t AntiAttack_IsHwRngActive(void)
{
    return s_hw_rng_ready;
}

/* ======================== 前序代码 / 入口出口 / 执行队列检查 ============== */

void AntiAttack_FlowBeginCycle(void)
{
    s_flow_mask = 0U;
    s_flow_mask_inv = 0xFFFFFFFFUL;
}

uint8_t AntiAttack_FlowCheckEntry(uint32_t step_bit, uint32_t required_prev_mask)
{
    uint32_t cur = s_flow_mask;
    uint32_t cur_inv = s_flow_mask_inv;

    ANTI_ATTACK_NOP_TRAP();

    /* 1. 校验流程标志原码与反码一致性 */
    if ((cur ^ cur_inv) != 0xFFFFFFFFUL)
    {
        s_flow_fault_cnt++;
        return 0U;
    }

    /* 2. 前序代码检查：必须已完成全部前置依赖步骤 */
    if ((cur & required_prev_mask) != required_prev_mask)
    {
        s_flow_fault_cnt++;
        return 0U;
    }

    /* 3. 防止单周期内非法重复进入同一关键函数 */
    if ((cur & step_bit) != 0U)
    {
        s_flow_fault_cnt++;
        return 0U;
    }

    return 1U;
}

void AntiAttack_FlowMarkExit(uint32_t step_bit)
{
    uint32_t next_mask = s_flow_mask | step_bit;
    s_flow_mask = next_mask;
    s_flow_mask_inv = ~next_mask;
}

uint8_t AntiAttack_FlowVerifyQueue(uint32_t expected_mask)
{
    uint32_t cur = s_flow_mask;
    uint32_t cur_inv = s_flow_mask_inv;

    if (((cur ^ cur_inv) != 0xFFFFFFFFUL) || (cur != expected_mask))
    {
        s_flow_fault_cnt++;
        return 0U;
    }
    return 1U;
}

uint32_t AntiAttack_GetFlowFaultCount(void)
{
    return s_flow_fault_cnt;
}
