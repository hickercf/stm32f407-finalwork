# STM32F407 高可靠智能安全监控与阈值控制系统（嵌入式系统综合实验）

基于 **华清远见 STM32F407IGTx（Cortex-M4）实验箱**，围绕 **抗干扰设计、容错设计、抗攻击设计** 三个核心维度构建的高可靠嵌入式软件工程。

## 核心特性

1. **功能与状态机设计（`App/app_fsm.c`）**
   - 完整闭环：ADC3 模拟量采集 + ZLG7290 矩阵键盘/8 位数码管 + 非阻塞无源蜂鸣器 + 继电器保护 + 4 路 LED 指示 + USART1 监控日志。
   - 5 状态机（`INIT / NORMAL / WARN / ALARM / FAULT`），带 `±50 mV` 回差防抖动与非法状态软件陷阱兜底。
2. **容错数据单元及读写修复（`Core/safe_data.c`）**
   - 所有关键运行数据存放在 `NOINIT` 保留区，采用 **三模冗余（TMR + 反码分散存储）**。
   - `SafeData_Read()` 执行三取二表决并自动原地修复单份损坏副本；`SafeData_Write()` 执行上下界检查与写后回读校验。
3. **冷（延时）/ 热启动管理（`Core/boot_mgr.c` + `MDK-ARM/FinalWork.sct`）**
   - 通过 `RCC->CSR` 复位标志与 `0x2001FC00` `UNINIT` 保留区魔数精准区分冷/热启动。
   - **冷启动**：执行 500ms 休眠稳定延时，初始化默认参数并写入魔数；**热启动**：跳过延时秒级恢复现场并累计热启动次数。
4. **抗干扰与工程规范（`Bsp/hw_io.c`、`Core/sys_power.c`、`Inc/stm32f4xx_hal_conf.h`）**
   - **单一硬件访问入口**：业务层全程纯内存操作，所有硬件读写集中收口于 `hw_io.c`。
   - **无“只执行一次”代码**：主循环周期性执行配置刷新、8 点去极值滑动平均滤波、输出内容全量刷新。
   - **非阻塞蜂鸣器 + WFI 休眠躲避干扰**：无源蜂鸣器改写为基于 SysTick 的非阻塞状态机；延时与空闲等待进入 `__WFI()` Sleep 模式。
   - **HAL 裁剪与 Level 0 调试**：`stm32f4xx_hal_conf.h` 仅启用 11 个必需模块；Keil 优化等级固定为 **Level 0 (`-O0`)**，看门狗默认宏屏蔽（`APP_ENABLE_WDT = 0`）。
5. **随机化抗攻击防护（`Core/anti_attack.c`）**
   - 配置 `PLLQ = 7`（48MHz）驱动片上硬件真随机数发生器 **RNG**（附软件熵源无缝回退）。
   - 支持随机任务调度洗牌（Fisher-Yates）、随机微抖动延时、随机伪操作与防故障注入双重反码校验。

## 目录结构

```text
finalwork/
├── Build-FinalWork.ps1          # Keil ARMCC 5 (Level 0) 一键命令行编译脚本
├── 实验记录.md                   # 开发排错记录与实机验证记录表
├── Inc/                         # 头文件（含裁剪后的 stm32f4xx_hal_conf.h）
├── Src/                         # 核心源码（safe_data / boot_mgr / sys_power / anti_attack / hw_io / app_fsm / main）
├── MDK-ARM/                     # Keil 工程 FinalWork.uvprojx、分散加载脚本 FinalWork.sct、编译产出
└── Drivers/                     # STM32F4xx HAL Driver 与 CMSIS
```

## 快速编译与验证

```powershell
powershell -ExecutionPolicy Bypass -File .\Build-FinalWork.ps1
```

将生成的 `MDK-ARM/Build/FinalWork.hex`（或 `.bin`）烧录至 STM32F407 实验箱，打开串口助手（`115200-8-N-1`），支持 ZLG7290 按键或串口单字符交互：

- `1` / `+`：报警阈值 `+50 mV`
- `2` / `-`：报警阈值 `-50 mV`
- `3` / `p`：切换数码管显示页面（电压与阈值 / 冷热启动统计 / 容错纠错统计）
- `4` / `c`：切换 ADC3 监控通道（CH0~CH3）
- `5` / `f`：注入单点 RAM 故障（演示三取二表决自动修复）
- `6` / `r`：触发软件热复位（演示热启动无延时恢复现场）
- `*` / `a`：告警消音 / 故障态恢复
- `#` / `s`：立即输出串口诊断报告
