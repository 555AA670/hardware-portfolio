# STM32G474 四开关 Buck-Boost 数字电源

基于 STM32G474 的四开关数字电源，使用 HRTIM 驱动两座半桥。已从早期双环 Buck 验证推进到同步 Buck、同步 Boost 和等压区交错偏置调制。PCB 和元器件按 100 V 耐压、400 W 功率设计（设计目标，不代表已完成额定功率验证）。配套 Windows 串口上位机与 C / MATLAB 模型。

**2026-12-05：Buck、Boost 与混合模式均已在独立固件下完成约130 W带载验证。** 等压混合模式已实现16 V→16 V、36 V→36 V闭环；跨模式自动、无扰切换与长期满功率热验证仍待完成。

![四开关电源实物与 Altium 3D 设计](images/board-and-3d-design.jpg)

## 项目概览

| 项目 | 配置 |
| --- | --- |
| 主控 | STM32G474RBTx，170 MHz |
| 拓扑 | 非隔离四开关 Buck-Boost |
| 设计耐压 | PCB 和元器件均为 100 V |
| 设计功率 | 400 W |
| 当前验证模式 | 独立同步 Buck、同步 Boost、交错偏置混合模式 |
| PWM | HRTIM，Buck / 混合约150 kHz；Boost开关桥200 kHz、输入桥50 kHz刷新 |
| 死区 | 120.588 ns |
| 带载工况 | 48→36 V、30→36 V、36→36 V，10 Ω；另有16→16 V及36→36 V／20 Ω |
| 带载效率 | 约96.1% / 95.1% / 94.8%（各工况板载估算中位数） |
| 功率级参数 | 电感 15 µH，输出电容名义约 901 µF |
| 控制环 | 历史v7双环；当前独立同步/混合模式为电压闭环与保护逻辑 |
| 上位机 | C# / Windows Forms，串口 115200 |
| 固件 | [2026-12-05 分工况源码及HEX](releases/20261205/README.md)；历史v7保留 |

[最新验证](#2026-12-05-最新验证) · [历史控制设计](#历史双环控制设计) · [板级验证](#板级验证) · [算法仿真](#算法仿真) · [硬件设计](#硬件设计) · [源码与固件](#源码与固件) · [硬件踩坑记录](hardware-notes.md)

## 2026-12-05 最新验证

以下为不同固定工况、独立固件的板级测试。功率及效率为串口板载电压/电流估算（启动后5 s至停止前样本的中位数），不作为经校准功率分析仪测得的绝对效率。

| 模式 | 输入 → 输出 | 负载 | 输出功率 | 板载估算效率 | 单次运行与结束 |
| --- | --- | ---: | ---: | ---: | --- |
| 同步 Buck v14 | 48 → 36 V | 10 Ω | 129.56 W | 96.1% | 210.24 s，正常停止 |
| 同步 Boost 50k | 30 → 36 V | 10 Ω | 130.10 W | 95.1% | 155.19 s，正常停止 |
| 混合 v2 | 16 → 16 V | 20 Ω | 12.69 W | 90.9% | 69.62 s，正常停止 |
| 混合 v1 | 36 → 36 V | 20 Ω | 65.00 W | 94.7% | 254.51 s，正常停止 |
| 混合 v1 | 36 → 36 V | 10 Ω | 129.56 W | 94.8% | 104.51 s，温度保护 |

![三个独立130W工况的电压、功率和温升](images/20261205/three-mode-validation.png)

混合模式使用单标量控制两桥占空比，大部分周期由两高侧共同导通。两桥为150.04 kHz、120.59 ns死区，保持自举刷新；输入桥有效指令上限88%，升压桥低侧上限18%。16 V首版在限制下约15.75 V，扩展升压侧调节范围后实测16.00 V。

### 输出纹波实测

SIGLENT SDS1202X-C，CH2、1 GSa/s；全带宽与20 MHz限带分别记录。

| 工况 | 全带宽 Vpp | 20 MHz Vpp |
| --- | ---: | ---: |
| 16→16 V / 20 Ω（初版欠压时） | 0.760～0.768 V | 106～108 mV |
| 36→36 V / 20 Ω | 1.56～1.60 V | 232 mV |
| 36→36 V / 10 Ω | 1.98～2.08 V | 332～336 mV |

![36V等压模式130W输出纹波及尖峰放大](images/20261205/mixed36-10ohm.png)

主要尖峰与150.04 kHz开关周期同步，36 V工况中主次尖峰间隔与Q4导通指令宽度一致；优先怀疑输出桥换流，尚未同步测得SW2验证。10 Ω持续运行输入桥温升较明显，温度保护未取消。

[三模式实测详情与原始数据](docs/three-mode-validation-20261205.md) · [混合调制设计与仿真](docs/mixed-mode-20261205.md) · [分工况源码与已校验HEX](releases/20261205/README.md)

## 历史双环控制设计

### 双环控制

电压外环根据输出电压误差给出输入电流参考，电流内环根据平均输入端口电流调整 PWM。控制链中加入前馈、滤波、参考斜坡和占空比限幅，轻载采用脉冲分配。

控制器使用同一份 [C 源码](CleanBuck36/Simulation/CurrentCascade/cascade_control.c)，同时用于 MCU 固件和离线仿真。

![双环控制结构](CleanBuck36/Simulation/Results/input-cascade/cascade-control-path.png)

### PWM 与保护

v7 中 Q1/Q2 由 HRTIM 输出互补 PWM，Q3/Q4 保持关闭。系统上电停波，通过上位机按钮启动；过流、过压、温度异常和控制超时均会停波并锁存故障。

[控制参数、PWM 定义与保护设置](docs/control-and-pwm.md)

## 板级验证

### 2026-10-27 双环 v7：48 V → 36 V 带载测试

10 Ω 负载下，输出保持在 36 V 附近，输出电流约 3.6 A。运行 66.35 秒后触发 code1 温度保护，四路门极输出关闭。

| 测试项 | 结果 |
| --- | --- |
| 输入电压 | 约 48 V |
| 输出电压 | 约 36 V |
| 输出电流 | 约 3.6 A |
| 输出功率 | 约 130 W |
| 效率 | 93.2% |
| 运行时间 | 66.35 秒 |
| 故障窗口 NTC 最高值 | NTC0：51.2 °C；NTC1：54.0 °C |
| 停机状态 | code1 温度保护，OEN=000 |

![48 V 转 36 V 带载运行曲线](images/v7-measured-run.png)

<details>
<summary>串口记录节选</summary>

```text
CASCADE Iref=2864mA Iobs=2861mA active=1
TEST DONE fw=CLEANBUCK36-CASCADE-20261027-v7 fault=1 OEN=000 startUsed=1
```

</details>

[完整测试记录](docs/test-results.md) · [串口日志](tests/v7-serial.jsonl) · [遥测数据](tests/v7-telemetry.csv)

### 早期调试记录

v6 近空载时，目标电压附近的遥测值为 **35.98–36.08 V**。开环 v12 在约 35 V 输入、10 Ω 负载下，输出约 **28.3–28.6 V、80–82 W**。

## 算法仿真

MATLAB 用于线性模型和参数设计，C 仿真使用固件中的控制算法。测试包含启动、负载变化、输入变化、采样误差和故障注入。

| 仿真检查 | 结果 |
| --- | --- |
| 线性模型组合 | 2313 组通过 |
| 非线性测试 | 31 项通过，包括跟踪、限流和保护关断 |
| 内环最小相位 / 增益裕量 | 54.85° / 11.50 dB |
| 外环最小相位 / 增益裕量 | 75.22° / 13.74 dB |

[仿真结果与运行方法](docs/simulation.md) · [场景数据](CleanBuck36/Simulation/Results/input-cascade/nonlinear/summary.csv)

## 硬件设计

### 功率级与驱动

输入桥和输出桥之间串联电感，输入、输出分别设置电流采样。下图为早期功率级与驱动原理图，输入桥驱动在调试中由 UCC27211 更换为 EG27211。

![功率级与驱动局部原理图，早期版本](hardware/power-stage-and-drivers.png)

### 电压与电流采样

输入和输出均有电压、电流采样。电压通路采用差分衰减，电流通路采用 **5 mΩ 分流电阻、约 20 倍放大**，信号经 RC 滤波后送入 ADC。

![电压与电流采样电路](hardware/voltage-current-sensing.png)

[器件配置与硬件版本记录](hardware/README.md)

## 源码与固件

| 资料 | 入口 |
| --- | --- |
| Altium 原理图与 PCB | [FSW 硬件工程](hardware/fsw-altium-20261028.zip?raw=true) |
| MCU 固件与 Keil 工程（近期独立工况） | [同步Buck](SyncClosedLoopBuck48V36)、[同步Boost](SyncClosedLoopBoost30V36)、[等压混合16V](MixedMode16V16)、[等压混合36V/20Ω](MixedMode36V36)、[36V/10Ω](MixedMode36V36Heavy10ohm) |
| 历史双环 MCU 固件与 Keil 工程 | [FirmwareCascade](CleanBuck36/FirmwareCascade) |
| 串口上位机 | [Monitor](CleanBuck36/FirmwareCascade/Monitor) |
| 近期已校验固件 | [2026-12-05 HEX与校验清单](releases/20261205/README.md) |
| 历史已烧录 v7 固件 | [CLEANBUCK36_BENCH.hex](releases/v7/CLEANBUCK36_BENCH.hex) |
| C / MATLAB 仿真 | [Simulation](CleanBuck36/Simulation) |
| 构建与使用 | [使用说明](docs/build-and-run.md) |
| 文件校验 | [SHA256SUMS.txt](SHA256SUMS.txt) |

[下载2026-10-28历史完整资料包](https://github.com/555AA670/hardware-portfolio/raw/refs/heads/main/projects/stm32g474-four-switch-buck-boost/releases/stm32g474-four-switch-20261028.zip)

硬件工程包含 PCB、5 张原理图及元件库，使用 Altium Designer 打开 FSBB.PrjPcb。

[许可说明](LICENSE-STATUS.md) · [返回项目列表](../../README.md)
