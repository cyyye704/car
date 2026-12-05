# STC32G144K246 独立解耦底层驱动与串口调试工程 (`project/`)

本目录包含与逐飞官方开源库**完全解耦**的自研智能车底层驱动（`bsp/`）、串口命令调试主程序（`app/`）、独立 Keil C251 工程（`mdk/`）以及无硬件本机 GCC 单元测试（`tests/`）。

编译后生成单一固件 `project/mdk/out_file/CAR_BSP.hex`，一次烧录即可在 MCU 上同时运行**双路有刷电机驱动、双路 1024 线 4 倍频正交编码器采集、UART1 不对称 DMA 收发与串口命令行控制**，同时为后续上层闭环 PID 预留了干净的标准接口（不侵入 `STC32G144K246_100Pin_Library/` 任何文件）。

---

## 一、目录结构

```text
project/
├── README.md                  # 工程说明、引脚定义、串口协议与接口文档
├── build.ps1                  # Keil C251 命令行一键编译脚本
├── bsp/                       # 硬件抽象与底层驱动层（供上层 PID/控制直接调用）
│   ├── bsp_config.h           # 统一引脚映射、频率、滤波、DMA 缓冲区与临界区保护
│   ├── bsp_motor.h / .c       # 9.6 kHz 1:1 零除法 PWM 电机驱动 + 5 ms 斜坡与 30 ms 换向死区
│   ├── bsp_encoder.h / .c     # 1024 线 4 倍频正交编码器 + 硬件数字滤波 + 无偏 Q2 速度滤波
│   └── bsp_uart_dma.h / .c    # UART1 不对称 DMA（512 B XRAM 大包链式发 + 64 B XRAM 小包中断收）
├── app/                       # 应用调度与串口命令解析层
│   ├── main.c                 # 5 ms 轻量化中断节拍 + 主循环调度 + 2 Hz 编码器/电机遥测上报
│   ├── uart_cmd.h / .c        # 无 sprintf 轻量级串口命令解析器与整数流式格式化工具
│   └── isr.h / .c             # 极简中断向量表（仅保留 UART1 TX/RX DMA 与 Timer0 向量）
├── mdk/
│   └── car_bsp.uvproj         # Keil C251 工程文件（目标 stc32g144k246，输出 CAR_BSP.hex）
└── tests/
    ├── run.ps1                # 本机 GCC 单元测试一键执行脚本
    ├── test_bsp.c             # 覆盖电机斜坡/死区、4 倍频编码器、DMA 链式收发与 CLI 解析的测试套件
    └── zf_common_headfile.h   # 主机侧硬件寄存器 Mock 头文件
```

---

## 二、硬件引脚与外设分配

| 模块 | 信号 | 核心板引脚 | 使用外设 / 备注 |
| --- | --- | --- | --- |
| 左轮电机 (`BSP_MOTOR_LEFT`) | `PWM1` / `DIR1` | `P7.4` / `P7.6` | `PWMB CH1`（9.6 kHz），`DIR=LOW` 为正转 |
| 右轮电机 (`BSP_MOTOR_RIGHT`) | `PWM2` / `DIR2` | `P7.5` / `P7.7` | `PWMB CH2`（9.6 kHz），`DIR=HIGH` 为正转 |
| 左轮编码器 (`BSP_ENC_LEFT`) | `A1` / `B1` | `P6.0` / `P6.2` | `PWMA` 正交模式 3（4 倍频），`ICxF=0x60` 硬件滤波 |
| 右轮编码器 (`BSP_ENC_RIGHT`) | `A2` / `B2` | `P4.0` / `P4.2` | `PWMC` 正交模式 3（4 倍频），`ICxF=0x60` 硬件滤波 |
| 调试串口 (`BSP_UART_PORT`) | `RX` / `TX` | `P3.6` / `P3.7` | `UART_1`（115200 8N1，占用 `TIM_1` 波特率发生器 + `DMA_UR1T/R`） |
| 系统节拍 & 状态灯 | — / `LED` | — / `P5.2` | `TIM_0` 5 ms 节拍中断；电机运行常亮，待机 1 Hz 闪烁 |

> **注意**：`UART_1` 为物理引脚 `P3.6 (RX)` / `P3.7 (TX)`，需通过 **USB 转 TTL 或无线串口模块**连接电脑（与核心板 Type-C 的 USB CDC 虚拟串口不是同一通道）。

---

## 三、核心底层设计与优化亮点

1. **电机驱动（`bsp_motor`）**
   - **上电与初始化零毛刺**：直接配置 `PWMB` 寄存器，发出转动指令前 `P7.4` / `P7.5` 全程严格保持低电平（0% 占空比），绕开官方库 `pwm_init()` 初始化瞬间拉高引脚的问题。
   - **9.6 kHz 1:1 零除法映射**：在 96 MHz 主频下 `96,000,000 / 9,600 = 10,000`（`PSCR=0`，`ARR=9999`），万分比占空比 `0..10000` 与硬件 `CCR` 比较值 **1:1 相等**，省去运行期 32 位乘除法。
   - **5 ms 非阻塞斜坡 + 30 ms 换向死区**：运行中切换方向时自动保留目标占空比，按 `10% / 5 ms` 平滑降速至 0% → 保持 30 ms（6 节拍）0% 死区等待预装载与反电动势泄放 → 切换 `DIR` 引脚 → 平滑升回设定占空比，保护 DRV8701E H 桥；`stop` 指令绕过斜坡零延迟急停。

2. **1024 线正交编码器（`bsp_encoder`）**
   - **真正 4 倍频 + 无预分频 + 硬件数字滤波**：配置 `SMCR=0x03`、`PSCR=0`、`CCMR=0x61`，发挥 1024 线编码器完整 4 倍频分辨率并硬件滤除电机高频干扰。
   - **防撕裂读取 + 无偏定点速度滤波**：16 位 `CNTR` 高低字节二次校验防撕裂；提供原始 20 ms 增量 `delta`、累计有符号脉冲 `total`（正转加、反转减）以及无偏 Q2 一阶低通滤波增量 `delta_filt`（停转精确归零不卡死），同时实时记录 `AB` 引脚电平与 4 态 `seen` 掩码辅助排查断线。

3. **不对称串口 DMA 与空间/效率优化（`bsp_uart_dma` & `uart_cmd`）**
   - **512 B XRAM 链式突发发送 + 64 B XRAM 单字节中断接收**：2 的幂环形缓冲区配合单周期按位与掩码（`& MASK`）回绕，中断内零取模除法、零解析负担；使用 `bsp_irq_save/restore` 保护嵌套临界区。
   - **全工程零 `sprintf` + 极简中断表**：自定义轻量整数/十六进制拼接函数替代 `<stdio.h>`，并在 `app/isr.c` 剔除未使用的摄像头/多路串口中断入口，显著降低 Flash 与 XRAM 占用。

---

## 四、串口调试指令与遥测格式

串口参数：**115200 波特率，8 数据位，1 停止位，无校验（8N1）**，每条指令以回车换行（`\r\n` 或 `\n`）结尾，不区分大小写：

| 指令示例 | 功能说明 | 回复示例 |
| --- | --- | --- |
| `start` | 双轮按当前方向以默认 30% 占空比平滑启动 | `OK: START 30%` |
| `stop` 或 `s` | 双轮立即急停（绕过斜坡直接置 0%） | `OK: STOP` |
| `pwm l 40` | 单独设置左轮（`l`）/右轮（`r`）/双轮（`b`）占空比为 `0..100`% | `OK: PWM L=40%` |
| `pwm 30 50` | 双轮差速快捷设置：左轮 30%，右轮 50% | `OK: PWM 30,50%` |
| `dir l1` / `dir l0` | 设置左轮（`l`）/右轮（`r`）/双轮（`b`）正转（`1`）或反转（`0`），支持 `dir l 1` 写法；运行中自动执行平滑减速→30 ms 死区→换向→平滑加速 | `OK: DIR L=FWD` / `OK: DIR L=REV` |
| `zero` | 清零两路编码器累计脉冲 `total`、滤波状态与 `seen` 掩码 | `OK: ZERO` |
| `help` | 打印支持的命令速查说明 | `CMDS: ...` |

系统每 **500 ms（2 Hz）** 自动通过 TX DMA 输出一行遥测数据：
```text
E1:+1024(+12,+11) AB=10/F | E2:+1020(+12,+11) AB=01/F | M:40%F,30%F
```
- `E1` / `E2`：`累计脉冲(20ms原始增量,20ms滤波增量) AB=当前引脚电平/四态掩码`（转动后掩码为 `F` 代表 A/B 两相信号均正常）。
- `M`：左右轮当前实际输出占空比与方向（`F` 正转 / `R` 反转）。

---

## 五、编译与单元测试

1. **运行无硬件本机 GCC 单元测试**（在仓库根目录执行）：
   ```powershell
   powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\project\tests\run.ps1
   ```
2. **Keil C251 编译生成固件**：
   - 用 Keil µVision 打开 `project/mdk/car_bsp.uvproj` 执行 Rebuild；或运行：
     ```powershell
     powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\project\build.ps1
     ```
   - 生成的固件位于 `project/mdk/out_file/CAR_BSP.hex`。

---

## 六、上层 PID 接入指引

后续编写闭环 PID 时无须改动 `bsp/`：
- 在 `project/app/main.c` 的 `app_step_5ms()` 内 `20 ms` 编码器采样处读取 `bsp_encoder_get(BSP_ENC_LEFT)->delta_filt`（或 `delta`）；
- 计算出左右轮带符号控制量（`-10000..+10000`）后调用 `bsp_motor_set_both(left_out, right_out)` 即可。
