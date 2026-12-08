/**
  ******************************************************************************
  * @file    hw_io.h
  * @brief   统一硬件访问层（全工程唯一调用外设硬件函数的收口模块）
  * @note    严格满足综合实验注意事项 #5、#7、#8：
  *          - HwIO_ConfigRefresh()   : 周期性重刷外设与 GPIO 配置（消除只执行一次的代码）
  *          - HwIO_InputReadAll()    : 唯一硬件输入入口（ADC 中值均值滤波 / 按键 / 串口）
  *          - HwIO_OutputRefreshAll(): 唯一硬件输出入口（LED / 继电器 / 非阻塞蜂鸣器 / 数码管）
  ******************************************************************************
  */

#ifndef __HW_IO_H
#define __HW_IO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 标准化逻辑按键事件枚举（屏蔽底层 ZLG7290 原始键码差异） */
typedef enum {
    KEY_EVT_NONE = 0,
    KEY_EVT_TH_UP,          /*!< 按键 '1' (0x1C): 报警阈值 +50 mV */
    KEY_EVT_TH_DOWN,        /*!< 按键 '2' (0x1B): 报警阈值 -50 mV */
    KEY_EVT_PAGE_NEXT,      /*!< 按键 '3' (0x1A): 切换数码管显示页面 (0->1->2) */
    KEY_EVT_CH_NEXT,        /*!< 按键 '4' (0x14): 切换 ADC3 监控通道 (CH0~CH3) */
    KEY_EVT_INJECT_FAULT,   /*!< 按键 '5' (0x13): 注入单点 RAM 故障（演示三取二自动修复） */
    KEY_EVT_WARM_RESET,     /*!< 按键 '6' (0x12): 触发软件热复位（演示热启动无延时恢复） */
    KEY_EVT_ACK_SILENCE,    /*!< 按键 '*' (0x02): 消音 / 尝试从故障态恢复 */
    KEY_EVT_STATUS_LOG      /*!< 按键 '#' (0x01): 立即打印一份详细串口诊断报告 */
} KeyEvent_t;

/** @brief 统一输入快照结构体（由 HwIO_InputReadAll 填充，供纯内存处理层读取） */
typedef struct {
    uint32_t   now_ms;          /*!< 当前系统毫秒时间戳 */
    uint16_t   adc_mv[4];       /*!< 4 路 ADC3 经中值均值滤波后的毫伏值 (0~3300 mV) */
    uint16_t   adc_raw_noise;   /*!< ADC 原始低位噪声（供抗攻击模块混熵） */
    KeyEvent_t key_event;       /*!< 经合法性过滤后的按键/串口等效事件 */
    uint8_t    zlg_online;      /*!< ZLG7290 I2C 通信健康标志 (1=正常, 0=离线/重试中) */
} HwInputSnapshot_t;

/** @brief 统一输出镜像结构体（由纯内存处理层生成，由 HwIO_OutputRefreshAll 周期刷到硬件） */
typedef struct {
    uint8_t  led_on[4];         /*!< 4 路 LED 开关状态 (1=亮, 0=灭)，对应 D1~D4 */
    uint8_t  relay_on;          /*!< 继电器开关状态 (1=吸合, 0=断开) */
    uint8_t  beep_pin_high;     /*!< 非阻塞蜂鸣器 PG6 当前瞬时电平 (1=高, 0=低) */
    uint8_t  seg_digits[8];     /*!< ZLG7290 8 位数码管段码缓存（低位索引 0 在最右） */
    uint8_t  force_seg_refresh; /*!< 周期全量刷新数码管标志 */
} HwOutputImage_t;

/**
  * @brief  外设首次硬件初始化（仅建立基本通道，后续由 HwIO_ConfigRefresh 周期刷新加固）
  */
void HwIO_Init(void);

/**
  * @brief  周期性配置刷新：重刷 GPIO 方向/输出属性并巡检 I2C/ADC/UART 状态
  */
void HwIO_ConfigRefresh(void);

/**
  * @brief  唯一硬件输入采集入口：ADC 中值均值滤波 + ZLG7290 按键 + 串口命令
  * @param  in_snapshot  输出内存输入快照
  */
void HwIO_InputReadAll(HwInputSnapshot_t *in_snapshot);

/**
  * @brief  唯一硬件输出刷新入口：将内存输出镜像全量写入 LED/继电器/蜂鸣器/数码管
  * @param  out_image    内存输出镜像
  */
void HwIO_OutputRefreshAll(const HwOutputImage_t *out_image);

/**
  * @brief  统一串口文本日志发送接口（集中收口于 hw_io）
  */
void HwIO_LogPrint(const char *msg);

/**
  * @brief  由 EXTI15_10 中断回调通知按键中断到来（仅置位软件标志，不在中断做 I2C 阻塞读）
  */
void HwIO_NotifyKeyIrq(void);

/**
  * @brief  由 USART1 中断回调通知收到单字节串口指令
  */
void HwIO_NotifyUartRxByte(uint8_t ch);

/**
  * @brief  获取数码管字符对应的 ZLG7290 段码（查表法，供内存层构建显示缓冲）
  * @param  ch       字符 ('0'~'9', 'A', 'b', 'C', 'd', 'E', 'F', 'H', 'P', '-', ' ')
  * @param  with_dp  是否点亮小数点 (1=亮, 0=灭)
  */
uint8_t HwIO_CharToSegCode(char ch, uint8_t with_dp);

#ifdef __cplusplus
}
#endif

#endif /* __HW_IO_H */
