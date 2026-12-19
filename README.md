# car：STC32G 小车开发工程

基于逐飞 STC32G144K246 100Pin CoreBoard、Keil C251 和 DRV8701E 双路有刷电机驱动，提供可在 VS Code 中使用的编译、日志、HEX 校验和主机逻辑测试流程。

**首次使用请从[环境配置与开发工作流](docs/development-workflow.md)开始。** 文档包含 Keil/STC 支持配置、常见错误定位、VS Code 任务、USB HID 烧录、接线和 Git 协作步骤。

## 当前功能

- E01：官方 LED 示例，用于验证工具链和下载流程。
- E14：P32 按一下，两轮沿固定方向持续运行；松开后再次按下停止。上电默认停止，长按不重复切换。
- E15 用 P3.2 启停，每 1 ms 根据各轮的速度误差和累计行程误差更新输出。右轮由电机 2 驱动，前进时 H1 的 `raw` 第一项减小。左轮由电机 1 驱动，前进时 H2 的第二项增大。任一轮约 600 ms 无足够净前进量，两轮一起停止。[接线、方向确认与实车结果](docs/motor-pid.md)
- E14 和 E15 均使用 17 kHz PWM。E14 的固定占空比 `MOTOR_DUTY_PERCENT` 为 **30**，E15 两轮独立闭环，输出上限均为 **30%**。
- 日志和新 HEX 必须通过构建脚本校验；编译成功与真实硬件运行结果分别记录。

E14 的 30% 版本已于 2026-10-17 通过 Keil 全量构建（0 Errors、0 Warnings）及 14 个固定场景、4 个固定种子随机序列的主机逻辑测试，仍需上板验证。此前仅确认过单路轻微转动，以及断开电机 12 V 时按键可切换蓝灯运行/停止状态。

E15 的这组参数已在双轮架空台架上连续通过 6 次从静止开始的 6 秒试验。目标为每 10 ms 前进 85 个编码器计数，各次最后 2 秒的平均值为右轮 83.82–85.51、左轮 84.40–85.61。低速时仍有瞬时波动。[架空实测与验收口径](docs/motor-pid.md#架空实测)

## 开始开发

```powershell
git clone https://github.com/cyyye704/car.git
cd car
code .
```

完成[必要配置](docs/development-workflow.md)后，在仓库根目录运行：

```powershell
# 官方 LED 示例
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build-led.ps1

# 双轮按键控制例程
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build-motor.ps1

# 应用逻辑测试，需要本机 GCC
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tests/motor/run.ps1
```

VS Code 的 `Ctrl+Shift+B` 当前默认编译 **LED**。编译电机程序请使用“终端 → 运行任务 → STC32G: Rebuild motor test (Keil C251)”，或通过“配置默认生成任务”切换默认项。

## 常用文件

| 路径 | 用途 |
| --- | --- |
| [电机 main.c](STC32G144K246_100Pin_Library/Example/Coreboard_Demo/E14_motor_test/user/main.c) | 占空比、P32 按键和双轮启停控制 |
| [电机 Keil 工程](STC32G144K246_100Pin_Library/Example/Coreboard_Demo/E14_motor_test/mdk/seekfree.uvproj) | `stc32g144k246` 目标 |
| [VS Code 任务](.vscode/tasks.json) | LED/电机编译与日志查看 |
| [构建脚本](scripts/build-motor.ps1) | 调用 Keil、保存日志并验证新 HEX |
| [主机测试](tests/motor/README.txt) | 不连接硬件即可检查按键状态逻辑 |
| [环境配置与开发工作流](docs/development-workflow.md) | 新电脑配置、编译、烧录与 Git 协作 |
| [原始环境诊断记录](docs/STC32G-workflow.txt) | 本机历史排查证据，不代表新机器已完成配置 |
| [电机调试记录](docs/STC32G-motor-first-test.txt) | 接线、各版实测状态与操作说明 |

电机 HEX 由本地构建生成，路径为：

```text
STC32G144K246_100Pin_Library/Example/Coreboard_Demo/E14_motor_test/mdk/out_file/MOTOR_TEST.hex
```

构建日志和验证结果分别位于 `.build/motor/latest.log`、`.build/motor/latest-result.json`。这些产物不提交到 Git；不能用旧 HEX 代替失败构建的结果。

## 上板操作

**E15 闭环电机固件一键烧录**。在仓库根目录运行：

```powershell
.\flash.cmd
```

首次在 AiCube-ISP 中选择 `STC32G144K246`，打开 `.build\flash\MOTOR_PID.hex`，勾选“当目标文件变化时自动装载并发送下载命令”。如果该文件还未生成，命令会生成并提示配置。保持 AiCube-ISP 打开，关闭占用核心板 CDC 串口的串口助手。旧固件首次升级可按住 P32、点按 RST、再松开 P32；新版支持自动进入 USB-Writer。每次操作前先将驱动拨到 **OFF** 并断开电机 12 V。[首次设置与结果确认](docs/motor-pid.md#一键烧录-e15)

烧录、复位或插拔 USB 前，先把驱动板拨到 **OFF**。核心板通过 USB 供电，12 V 只接电机驱动电源端。烧录后等蓝灯间歇闪烁，再接通电机电源、开启驱动，并架空车轮验证按键启停。运行时蓝灯常亮；异常时拨 OFF 并断开电机电源。完整 HID 下载步骤与接线表见[开发工作流](docs/development-workflow.md)。

## 许可证与来源

保留逐飞源码版权声明和 GPL 许可证，详见 [LICENSE](LICENSE) 与 [UPSTREAM.md](UPSTREAM.md)。本仓库不包含 Keil 安装程序或许可证。
