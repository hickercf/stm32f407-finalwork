/**
  ******************************************************************************
  * @file    hw_io.c
  * @brief   统一硬件访问层实现（全工程唯一调用外设硬件函数的模块）
  * @note    严格满足：
  *          - 注意 #5：配置刷新、输入滤波（8点去极值均值）、输出内容周期刷新
  *          - 注意 #7：硬件读写集中收口于本文件，业务层零硬件函数调用
  *          - 注意 #8：无“只执行一次”的脆弱外设配置，主循环周期重刷加固
  ******************************************************************************
  */

#include "hw_io.h"
#include "app_config.h"
#include "stm32f4xx_hal.h"
#include <string.h>

/* ======================== 全局 HAL 外设句柄 =============================== */
UART_HandleTypeDef g_huart1;
I2C_HandleTypeDef  g_hi2c1;
ADC_HandleTypeDef  g_hadc3;
DMA_HandleTypeDef  g_hdma_adc3;

/* ======================== 内部硬件缓冲与滤波状态 ========================== */
#define ADC_CH_COUNT          4U
#define ADC_FILTER_DEPTH      8U

static __IO uint16_t s_adc_dma_buf[ADC_CH_COUNT] = { 0U, 0U, 0U, 0U };
static uint16_t s_adc_win[ADC_CH_COUNT][ADC_FILTER_DEPTH];
static uint8_t  s_adc_win_idx = 0U;
static uint8_t  s_adc_win_filled = 0U;

static volatile uint8_t s_key_irq_flag = 0U;
static uint32_t s_last_key_ms = 0U;

static uint8_t s_uart_rx_byte = 0U;
static volatile uint8_t s_uart_cmd_ready = 0U;
static volatile uint8_t s_uart_cmd_char = 0U;

static uint8_t s_zlg_online = 1U;
static uint32_t s_zlg_retry_after_ms = 0U;

/* ======================== 内部外设初始化辅助函数 ========================== */

/**
  * @brief  配置并周期刷新所有板载控制 GPIO（LED、蜂鸣器、继电器、按键中断）
  */
static void HwIO_RefreshGpioConfig(void)
{
    GPIO_InitTypeDef gpio;

    __GPIOA_CLK_ENABLE();
    __GPIOB_CLK_ENABLE();
    __GPIOC_CLK_ENABLE();
    __GPIOD_CLK_ENABLE();
    __GPIOF_CLK_ENABLE();
    __GPIOG_CLK_ENABLE();
    __GPIOH_CLK_ENABLE();

    /* 4 路 LED 输出 (D1=PF10, D2=PC0, D3=PB15, D4=PH15) */
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_LOW;

    gpio.Pin = GPIO_PIN_10;
    HAL_GPIO_Init(GPIOF, &gpio);

    gpio.Pin = GPIO_PIN_0;
    HAL_GPIO_Init(GPIOC, &gpio);

    gpio.Pin = GPIO_PIN_15;
    HAL_GPIO_Init(GPIOB, &gpio);

    gpio.Pin = GPIO_PIN_15;
    HAL_GPIO_Init(GPIOH, &gpio);

    /* 蜂鸣器 (PG6) 与 继电器 (PG8) 推挽输出 */
    gpio.Pin = GPIO_PIN_6 | GPIO_PIN_8;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_MEDIUM;
    HAL_GPIO_Init(GPIOG, &gpio);

    /* ZLG7290 按键中断脚 (PD13 下降沿触发) */
    gpio.Pin = GPIO_PIN_13;
    gpio.Mode = GPIO_MODE_IT_FALLING;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOD, &gpio);

    HAL_NVIC_SetPriority(EXTI15_10_IRQn, 3, 0);
    HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

static void HwIO_InitUart1(void)
{
    g_huart1.Instance = USART1;
    g_huart1.Init.BaudRate = 115200U;
    g_huart1.Init.WordLength = UART_WORDLENGTH_8B;
    g_huart1.Init.StopBits = UART_STOPBITS_1;
    g_huart1.Init.Parity = UART_PARITY_NONE;
    g_huart1.Init.Mode = UART_MODE_TX_RX;
    g_huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    g_huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    (void)HAL_UART_Init(&g_huart1);

    (void)HAL_UART_Receive_IT(&g_huart1, &s_uart_rx_byte, 1U);
}

static void HwIO_InitI2c1(void)
{
    /* STM32F4 Errata: 通过 RCC 强制复位 I2C1 清除初始化瞬间的虚假 BUSY=1 锁存 */
    __HAL_RCC_I2C1_CLK_ENABLE();
    __HAL_RCC_I2C1_FORCE_RESET();
    __NOP(); __NOP(); __NOP(); __NOP();
    __HAL_RCC_I2C1_RELEASE_RESET();

    g_hi2c1.Instance = I2C1;
    g_hi2c1.Init.ClockSpeed = 100000U;
    g_hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
    g_hi2c1.Init.OwnAddress1 = 0U;
    g_hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    g_hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLED;
    g_hi2c1.Init.OwnAddress2 = 0U;
    g_hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_ENABLED;
    g_hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLED;
    (void)HAL_I2C_Init(&g_hi2c1);
}

static void HwIO_InitAdc3(void)
{
    ADC_ChannelConfTypeDef ch_cfg;

    g_hadc3.Instance = ADC3;
    g_hadc3.Init.ClockPrescaler = ADC_CLOCKPRESCALER_PCLK_DIV4;
    g_hadc3.Init.Resolution = ADC_RESOLUTION12b;
    g_hadc3.Init.ScanConvMode = ENABLE;
    g_hadc3.Init.ContinuousConvMode = ENABLE;
    g_hadc3.Init.DiscontinuousConvMode = DISABLE;
    g_hadc3.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    g_hadc3.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    g_hadc3.Init.NbrOfConversion = ADC_CH_COUNT;
    g_hadc3.Init.DMAContinuousRequests = ENABLE;
    g_hadc3.Init.EOCSelection = EOC_SEQ_CONV;
    (void)HAL_ADC_Init(&g_hadc3);

    ch_cfg.SamplingTime = ADC_SAMPLETIME_112CYCLES;

    ch_cfg.Channel = ADC_CHANNEL_4;
    ch_cfg.Rank = 1U;
    (void)HAL_ADC_ConfigChannel(&g_hadc3, &ch_cfg);

    ch_cfg.Channel = ADC_CHANNEL_5;
    ch_cfg.Rank = 2U;
    (void)HAL_ADC_ConfigChannel(&g_hadc3, &ch_cfg);

    ch_cfg.Channel = ADC_CHANNEL_6;
    ch_cfg.Rank = 3U;
    (void)HAL_ADC_ConfigChannel(&g_hadc3, &ch_cfg);

    ch_cfg.Channel = ADC_CHANNEL_7;
    ch_cfg.Rank = 4U;
    (void)HAL_ADC_ConfigChannel(&g_hadc3, &ch_cfg);

    (void)HAL_ADC_Start_DMA(&g_hadc3, (uint32_t *)s_adc_dma_buf, ADC_CH_COUNT);
}

/**
  * @brief  快速检查 I2C1 总线状态，避免 2015 HAL 库内部 I2C_TIMEOUT_BUSY_FLAG(10s) 硬编码卡顿
  */
static uint8_t HwIO_I2cBusReadyOrRecover(void)
{
    uint32_t now = HAL_GetTick();

    /* 若检测到 ZLG7290 离线，按 2 秒退避周期重探，防止主循环被 I2C 超时拖慢 */
    if ((s_zlg_online == 0U) && ((int32_t)(now - s_zlg_retry_after_ms) < 0))
    {
        return 0U;
    }

    if (__HAL_I2C_GET_FLAG(&g_hi2c1, I2C_FLAG_BUSY) != RESET)
    {
        /* 通过 RCC 强制复位释放虚假 BUSY 锁存 */
        HwIO_InitI2c1();

        if (__HAL_I2C_GET_FLAG(&g_hi2c1, I2C_FLAG_BUSY) != RESET)
        {
            s_zlg_online = 0U;
            s_zlg_retry_after_ms = now + 2000U;
            return 0U;
        }
    }
    return 1U;
}

/**
  * @brief  带总线预检、超时与离线退避的 ZLG7290 I2C 读函数
  */
static uint8_t HwIO_ZlgRead(uint8_t reg_addr, uint8_t *buf, uint8_t len)
{
    if (HwIO_I2cBusReadyOrRecover() == 0U)
    {
        return 0U;
    }

    if (HAL_I2C_Mem_Read(&g_hi2c1,
                         APP_ZLG7290_ADDR_READ,
                         reg_addr,
                         I2C_MEMADD_SIZE_8BIT,
                         buf,
                         len,
                         APP_I2C_TIMEOUT_MS) == HAL_OK)
    {
        s_zlg_online = 1U;
        return 1U;
    }

    /* 失败后立即软复位释放 I2C 总线并进入 2 秒离线退避，彻底杜绝 10s BUSY 卡顿 */
    SET_BIT(g_hi2c1.Instance->CR1, I2C_CR1_SWRST);
    CLEAR_BIT(g_hi2c1.Instance->CR1, I2C_CR1_SWRST);
    HwIO_InitI2c1();
    s_zlg_online = 0U;
    s_zlg_retry_after_ms = HAL_GetTick() + 2000U;
    return 0U;
}

/**
  * @brief  带总线预检、超时与离线退避的 ZLG7290 I2C 写函数
  */
static uint8_t HwIO_ZlgWrite(uint8_t reg_addr, const uint8_t *buf, uint8_t len)
{
    if (HwIO_I2cBusReadyOrRecover() == 0U)
    {
        return 0U;
    }

    if (HAL_I2C_Mem_Write(&g_hi2c1,
                          APP_ZLG7290_ADDR_WRITE,
                          reg_addr,
                          I2C_MEMADD_SIZE_8BIT,
                          (uint8_t *)buf,
                          len,
                          APP_I2C_TIMEOUT_MS) == HAL_OK)
    {
        s_zlg_online = 1U;
        return 1U;
    }

    /* 失败后立即软复位释放 I2C 总线并进入 2 秒离线退避，彻底杜绝 10s BUSY 卡顿 */
    SET_BIT(g_hi2c1.Instance->CR1, I2C_CR1_SWRST);
    CLEAR_BIT(g_hi2c1.Instance->CR1, I2C_CR1_SWRST);
    HwIO_InitI2c1();
    s_zlg_online = 0U;
    s_zlg_retry_after_ms = HAL_GetTick() + 2000U;
    return 0U;
}

/**
  * @brief  ZLG7290 原始键码白名单映射（过滤干扰产生的非法键码）
  */
static KeyEvent_t HwIO_MapZlgKeyCode(uint8_t raw_key)
{
    switch (raw_key)
    {
        case 0x1CU: return KEY_EVT_TH_UP;        /* '1': 阈值 +50mV */
        case 0x1BU: return KEY_EVT_TH_DOWN;      /* '2': 阈值 -50mV */
        case 0x1AU: return KEY_EVT_PAGE_NEXT;    /* '3': 切换显示页 */
        case 0x14U: return KEY_EVT_CH_NEXT;      /* '4': 切换 ADC 通道 */
        case 0x13U: return KEY_EVT_INJECT_FAULT; /* '5': 单点故障注入测试 */
        case 0x12U: return KEY_EVT_WARM_RESET;   /* '6': 触发软件热复位 */
        case 0x02U: return KEY_EVT_ACK_SILENCE;  /* '*': 消音/故障复位 */
        case 0x01U: return KEY_EVT_STATUS_LOG;   /* '#': 立即输出诊断报告 */
        default:    return KEY_EVT_NONE;         /* 白名单外键值全部丢弃 */
    }
}

/**
  * @brief  串口指令映射（与物理按键等价，方便无按键板或远程演示）
  */
static KeyEvent_t HwIO_MapUartChar(uint8_t ch)
{
    switch (ch)
    {
        case '1': case '+': return KEY_EVT_TH_UP;
        case '2': case '-': return KEY_EVT_TH_DOWN;
        case '3': case 'p': case 'P': return KEY_EVT_PAGE_NEXT;
        case '4': case 'c': case 'C': return KEY_EVT_CH_NEXT;
        case '5': case 'f': case 'F': return KEY_EVT_INJECT_FAULT;
        case '6': case 'r': case 'R': return KEY_EVT_WARM_RESET;
        case '*': case 'a': case 'A': return KEY_EVT_ACK_SILENCE;
        case '#': case 's': case 'S': return KEY_EVT_STATUS_LOG;
        default: return KEY_EVT_NONE;
    }
}

/**
  * @brief  8 点去极值滑动平均滤波（含冗余循环次数判断与两次独立毫伏计算比对）
  */
static uint16_t HwIO_FilterChannelMv(uint8_t ch)
{
    uint8_t i;
    uint8_t loop_guard = 0U;
    uint8_t count = (s_adc_win_filled != 0U) ? ADC_FILTER_DEPTH : s_adc_win_idx;
    uint32_t sum = 0U;
    uint16_t min_v = 0xFFFFU;
    uint16_t max_v = 0U;
    uint32_t avg_raw;
    uint32_t mv_calc_1;
    uint32_t mv_calc_2;

    if (count == 0U)
    {
        return 0U;
    }

    for (i = 0U; i < count; i++)
    {
        uint16_t v = s_adc_win[ch][i];
        sum += v;
        if (v < min_v) { min_v = v; }
        if (v > max_v) { max_v = v; }
        loop_guard++;
    }

    /* 冗余循环次数判断：防止故障注入提前跳出滤波循环 */
    if ((i != count) || (loop_guard != count))
    {
        return 0U;
    }

    if (count >= 4U)
    {
        avg_raw = (sum - min_v - max_v) / (uint32_t)(count - 2U);
    }
    else
    {
        avg_raw = sum / (uint32_t)count;
    }

    /* 多次计算比对（执行冗余）：用两种等价定点公式独立计算毫伏值并交叉核对 */
    mv_calc_1 = (avg_raw * 3300UL) >> 12U;
    mv_calc_2 = (avg_raw * 3300UL) / 4096UL;
    if (mv_calc_1 != mv_calc_2)
    {
        mv_calc_1 = (avg_raw * 3300UL) / 4096UL;
    }

    return (uint16_t)mv_calc_1;
}

/* ======================== 对外公开的统一硬件接口 ========================== */

void HwIO_Init(void)
{
    /* 安全初始电平：熄灭所有 LED，关闭蜂鸣器与继电器 */
    HwIO_RefreshGpioConfig();
    HAL_GPIO_WritePin(GPIOF, GPIO_PIN_10, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_0,  GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_15, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOH, GPIO_PIN_15, GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOG, GPIO_PIN_6,  GPIO_PIN_RESET);
    HAL_GPIO_WritePin(GPIOG, GPIO_PIN_8,  GPIO_PIN_RESET);

    HwIO_InitUart1();
    HwIO_InitI2c1();
    HwIO_InitAdc3();
}

void HwIO_ConfigRefresh(void)
{
    /* 1. 周期重刷 GPIO 方向、推挽与中断配置，防止干扰翻转寄存器 */
    HwIO_RefreshGpioConfig();

    /* 2. 巡检 I2C1 状态：若总线锁死或错误则自动恢复重建 */
    if ((HAL_I2C_GetState(&g_hi2c1) == HAL_I2C_STATE_ERROR) ||
        (HAL_I2C_GetState(&g_hi2c1) == HAL_I2C_STATE_RESET))
    {
        (void)HAL_I2C_DeInit(&g_hi2c1);
        HwIO_InitI2c1();
    }

    /* 3. 巡检 ADC3 DMA 状态：确保模拟采样持续运行 */
    if (HAL_ADC_GetState(&g_hadc3) == HAL_ADC_STATE_RESET)
    {
        HwIO_InitAdc3();
    }

    /* 4. 巡检 USART1 接收中断：若发生帧错/溢出导致停收，自动重新挂接接收中断 */
    if ((g_huart1.State == HAL_UART_STATE_READY) ||
        (g_huart1.State == HAL_UART_STATE_ERROR))
    {
        __HAL_UART_CLEAR_OREFLAG(&g_huart1);
        (void)HAL_UART_Receive_IT(&g_huart1, &s_uart_rx_byte, 1U);
    }
}

void HwIO_InputReadAll(HwInputSnapshot_t *in_snapshot)
{
    uint8_t ch;
    uint32_t now = HAL_GetTick();
    KeyEvent_t evt = KEY_EVT_NONE;

    if (in_snapshot == (HwInputSnapshot_t *)0)
    {
        return;
    }

    in_snapshot->now_ms = now;

    /* 1. 采集 4 路 ADC3 DMA 最新值并送入 8 点去极值滑动窗口滤波 */
    in_snapshot->adc_raw_noise = (uint16_t)(s_adc_dma_buf[0] ^ s_adc_dma_buf[1] ^
                                            s_adc_dma_buf[2] ^ s_adc_dma_buf[3]);
    for (ch = 0U; ch < ADC_CH_COUNT; ch++)
    {
        s_adc_win[ch][s_adc_win_idx] = s_adc_dma_buf[ch];
    }
    s_adc_win_idx++;
    if (s_adc_win_idx >= ADC_FILTER_DEPTH)
    {
        s_adc_win_idx = 0U;
        s_adc_win_filled = 1U;
    }

    for (ch = 0U; ch < ADC_CH_COUNT; ch++)
    {
        in_snapshot->adc_mv[ch] = HwIO_FilterChannelMv(ch);
    }

    /* 2. 读取 ZLG7290 按键（带 150ms 软件防抖 + 白名单过滤） */
    if (s_key_irq_flag != 0U)
    {
        s_key_irq_flag = 0U;
        if ((now - s_last_key_ms) >= 150U)
        {
            uint8_t key_raw = 0U;
            if (HwIO_ZlgRead(APP_ZLG7290_REG_KEY, &key_raw, 1U) != 0U)
            {
                evt = HwIO_MapZlgKeyCode(key_raw);
                if (evt != KEY_EVT_NONE)
                {
                    s_last_key_ms = now;
                }
            }
        }
    }

    /* 3. 若无物理按键事件，检查串口调试指令 */
    if ((evt == KEY_EVT_NONE) && (s_uart_cmd_ready != 0U))
    {
        uint8_t c = s_uart_cmd_char;
        s_uart_cmd_ready = 0U;
        evt = HwIO_MapUartChar(c);
    }

    in_snapshot->key_event = evt;
    in_snapshot->zlg_online = s_zlg_online;
}

void HwIO_OutputRefreshAll(const HwOutputImage_t *out_image)
{
    if (out_image == (const HwOutputImage_t *)0)
    {
        return;
    }

    /* 1. 全量周期刷新 4 路 LED（低电平点亮） */
    HAL_GPIO_WritePin(GPIOF, GPIO_PIN_10, (out_image->led_on[0] != 0U) ? GPIO_PIN_RESET : GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_0,  (out_image->led_on[1] != 0U) ? GPIO_PIN_RESET : GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_15, (out_image->led_on[2] != 0U) ? GPIO_PIN_RESET : GPIO_PIN_SET);
    HAL_GPIO_WritePin(GPIOH, GPIO_PIN_15, (out_image->led_on[3] != 0U) ? GPIO_PIN_RESET : GPIO_PIN_SET);

    /* 2. 全量周期刷新继电器（PG8 高电平吸合） */
    HAL_GPIO_WritePin(GPIOG, GPIO_PIN_8, (out_image->relay_on != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);

    /* 3. 全量刷新非阻塞无源蜂鸣器瞬时电平（PG6） */
    HAL_GPIO_WritePin(GPIOG, GPIO_PIN_6, (out_image->beep_pin_high != 0U) ? GPIO_PIN_SET : GPIO_PIN_RESET);

    /* 4. 周期全量刷新 ZLG7290 8 位数码管（避免只写一次被干扰花屏） */
    if (out_image->force_seg_refresh != 0U)
    {
        (void)HwIO_ZlgWrite(APP_ZLG7290_REG_DP0, out_image->seg_digits, 8U);
    }
}

void HwIO_LogPrint(const char *msg)
{
    uint16_t len;

    if (msg == (const char *)0)
    {
        return;
    }

    len = (uint16_t)strlen(msg);
    if (len > 0U)
    {
        (void)HAL_UART_Transmit(&g_huart1, (uint8_t *)msg, len, 50U);
    }
}

void HwIO_NotifyKeyIrq(void)
{
    s_key_irq_flag = 1U;
}

void HwIO_NotifyUartRxByte(uint8_t ch)
{
    s_uart_cmd_char = ch;
    s_uart_cmd_ready = 1U;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        HwIO_NotifyUartRxByte(s_uart_rx_byte);
        (void)HAL_UART_Receive_IT(&g_huart1, &s_uart_rx_byte, 1U);
    }
}

uint8_t HwIO_CharToSegCode(char ch, uint8_t with_dp)
{
    /* 位序与官方 9_ZLG7290 例程完全一致：bit7..bit0 = a b c d e f g dp */
    uint8_t code = 0x00U;

    switch (ch)
    {
        case '0': code = 0xFCU; break;
        case '1': code = 0x60U; break;
        case '2': code = 0xDAU; break;
        case '3': code = 0xF2U; break;
        case '4': code = 0x66U; break;
        case '5': code = 0xB6U; break;
        case '6': code = 0xBEU; break;
        case '7': code = 0xE0U; break;
        case '8': code = 0xFEU; break;
        case '9': code = 0xE6U; break;
        case 'A': code = 0xEEU; break;
        case 'b': code = 0x3EU; break;
        case 'C': code = 0x9CU; break;
        case 'd': code = 0x7AU; break;
        case 'E': code = 0x9EU; break;
        case 'F': code = 0x8EU; break;
        case 'H': code = 0x6EU; break;
        case 'L': code = 0x1CU; break;
        case 'P': code = 0xCEU; break;
        case 'S': code = 0xB6U; break;
        case '-': code = 0x02U; break;
        case ' ': default: code = 0x00U; break;
    }

    if (with_dp != 0U)
    {
        code |= 0x01U;
    }
    return code;
}
