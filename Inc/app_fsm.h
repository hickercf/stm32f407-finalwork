/**
  ******************************************************************************
  * @file    app_fsm.h
  * @brief   纯内存核心业务逻辑、状态机与非阻塞蜂鸣器控制模块
  * @note    严格遵循注意事项 #1、#7、#10：
  *          - 全程仅操作内存变量与 SafeData 数据单元，零硬件函数调用
  *          - 内置清晰的状态机、回差判决、非阻塞无源蜂鸣器节拍器与数码管编码
  ******************************************************************************
  */

#ifndef __APP_FSM_H
#define __APP_FSM_H

#include <stdint.h>
#include "hw_io.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief 系统核心状态机枚举 */
typedef enum {
    APP_STATE_INIT   = 0,    /*!< 启动初始化自检态 */
    APP_STATE_NORMAL = 1,    /*!< 正常监控态 */
    APP_STATE_WARN   = 2,    /*!< 预警态（接近上限阈值） */
    APP_STATE_ALARM  = 3,    /*!< 报警态（超限，继电器动作 + 急促蜂鸣） */
    APP_STATE_FAULT  = 4     /*!< 严重容错故障安全降级态 */
} AppState_t;

/**
  * @brief  初始化纯内存业务运行时上下文（启动后调用）
  */
void AppFsm_Init(void);

/**
  * @brief  执行一次核心输入事件处理（按键调节阈值、切页、故障注入、软复位请求）
  * @param  in  内存输入快照
  */
void AppFsm_ProcessInputEvents(const HwInputSnapshot_t *in);

/**
  * @brief  执行一次核心状态机转移与安全回差判决（含抗攻击双重反码校验）
  * @param  in  内存输入快照
  */
void AppFsm_StepStateMachine(const HwInputSnapshot_t *in);

/**
  * @brief  更新纯内存输出镜像（LED / 继电器 / 非阻塞蜂鸣器节拍 / 数码管显示缓冲）
  * @param  in   内存输入快照
  * @param  out  输出内存镜像
  */
void AppFsm_BuildOutputImage(const HwInputSnapshot_t *in, HwOutputImage_t *out);

/**
  * @brief  格式化一份诊断日志到缓冲区（供串口周期或按键触发输出）
  * @param  buf       目标字符串缓冲区
  * @param  buf_size  缓冲区大小
  * @param  in        当前输入快照
  * @param  task_seq  本次主循环随机任务调度序列字符串
  */
void AppFsm_FormatStatusReport(char *buf, uint32_t buf_size,
                               const HwInputSnapshot_t *in,
                               const char *task_seq);

/**
  * @brief  查询业务层是否请求了软件热复位（由 main 统一执行复位）
  */
uint8_t AppFsm_IsSoftResetRequested(void);

/**
  * @brief  查询业务层是否请求了立即打印诊断报告（读后自动清除）
  */
uint8_t AppFsm_ConsumeImmediateLogRequest(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_FSM_H */
