/**
  ******************************************************************************
  * @file    anti_attack.c
  * @brief   基于随机化的嵌入式抗攻击模块实现（硬件 RNG + 软件熵源回退）
  ******************************************************************************
  */

#include "anti_attack.h"
#include "app_config.h"
#include "stm32f4xx_hal.h"

static RNG_HandleTypeDef s_hrng;
static uint8_t s_hw_rng_ready = 0U;
static uint32_t s_sw_prng_state = 0xA5C35A3CUL;

/** @brief 防止编译器优化掉伪操作与抖动循环的易失累加器 */
static volatile uint32_t s_dummy_sink = 0U;

void AntiAttack_Init(void)
{
    uint32_t first_rand = 0U;

    /* 先用芯片唯一 ID 与 SysTick 混合初始化软件回退种子 */
    s_sw_prng_state ^= HAL_GetTick();
    s_sw_prng_state ^= *(const volatile uint32_t *)0x1FFF7A10UL;
    if (s_sw_prng_state == 0U)
    {
        s_sw_prng_state = 0x13579BDFUL;
    }

    /* 尝试启动 STM32F407 片上硬件真随机数发生器 (需 PLL48CLK = 48MHz) */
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
    uint32_t hw_val = 0U;

    if (s_hw_rng_ready != 0U)
    {
        if (HAL_RNG_GenerateRandomNumber(&s_hrng, &hw_val) == HAL_OK)
        {
            /* 同时将硬件真随机数混入软件熵池 */
            s_sw_prng_state ^= hw_val;
            return hw_val;
        }
    }

    /* 软件 xorshift32 回退生成器 */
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
    /* 168MHz 下每微秒约需 ~28 次易失循环（Level 0 下精确度足够实现时序随机化） */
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

    if ((order == (uint8_t *)0) || (count <= 1U))
    {
        return;
    }

    /* Fisher-Yates 随机洗牌，打破固定执行顺序 */
    for (i = (uint8_t)(count - 1U); i > 0U; i--)
    {
        uint8_t j = (uint8_t)(AntiAttack_GetRandom32() % (uint32_t)(i + 1U));
        uint8_t tmp = order[i];
        order[i] = order[j];
        order[j] = tmp;
    }
#else
    (void)order;
    (void)count;
#endif
}

uint8_t AntiAttack_DoubleCheckEqual(uint32_t a, uint32_t b)
{
    /* 第一次正向判断 */
    if (a != b)
    {
        return 0U;
    }

#if (APP_ENABLE_ANTI_ATTACK == 1U)
    /* 插入随机微抖动与伪操作，打乱故障注入攻击者的精确触发时机 */
    AntiAttack_RandomJitterUs(15U);
    AntiAttack_RandomDummyOps();
#endif

    /* 第二次反码独立复核 */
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
