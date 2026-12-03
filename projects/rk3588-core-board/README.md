# RK3588 六层核心板

基于 Rockchip RK3588 的自制核心板，完成电路设计、六层 PCB 布局布线、手工焊接及系统启动调试。在同一块样机上实现 Android 12 图形系统运行、内存测试与 CPU / NPU 本地大模型推理，将硬件设计落实到可运行的应用平台。

运行的 Android 12 镜像修改自**香橙派 5 Plus**，原理图参考 **Rockchip 官方 RK3588 AIOT 参考设计**。

底板尚未完成，外设还未验证，因此暂不开源 PCB 文件。

![RK3588 核心板实物与 PCB 设计](images/web-board.jpg)

## 项目概览

| 项目 | 内容 |
| --- | --- |
| 主处理器 | Rockchip RK3588 |
| 内存 | 4 GB LPDDR4X，四通道，初始化频点 2112 MHz |
| 存储 | eMMC，日志识别用户区 14910 MB，8-bit 总线、200 MHz 时钟 |
| PCB | 六层板，0.3/0.4 mm 免费过孔规格 |
| 层叠结构 | T — GND — PWR — PWR — GND — B |
| 系统应用 | Android 12 图形界面、3D 游戏、本地大模型对话 |
| 调试与连接 | 串口、USB OTG、ADB、scrcpy 投屏与音频转发、USB 网络共享 |

[应用成果](#应用成果) · [板级验证](#板级验证) · [固件下载](#固件下载) · [PCB 设计](#pcb-设计) · [硬件踩坑记录](hardware-notes.md)

## 应用成果

### NPU 本地大模型推理

使用 RKLLM 在 RK3588 上部署 **Qwen3.5-2B W8A8** 模型，完成中文交互与连续对话。运行截图中启用了 3 个 NPU 核心，并记录了模型加载、文本预填充和生成阶段的数据。

一次中文回答生成 162 个 token，生成速度为 **7.88 token/s**，预填充速度为 **42.04 token/s**，峰值内存占用约 **2257 MB**。这项应用把核心板的内存、电源与 NPU 运行环境串联到实际推理任务中。

![Qwen3.5-2B NPU 中文对话与性能数据](images/npu-qwen35-2b.png)

### CPU 本地大模型推理

通过 **llama.cpp** 加载 **Qwen3.5-4B Q4_K_M GGUF** 模型，在板端完成多轮文本交互。截图中的生成速度约为 **5.3–7.2 token/s**，展示了同一硬件平台上的 CPU 推理方案与命令行应用部署能力。

![llama.cpp 运行 Qwen3.5-4B](images/cpu-qwen35-4b.png)

### Android 图形系统与 3D 应用

核心板成功启动 Android 12，通过 USB OTG 接入电脑，使用 ADB 安装应用、scrcpy 显示并操作安卓界面。《我的世界》试玩版已进入实际游戏场景，展示了样机运行图形系统与 3D 应用的成果。

同一 OTG 接口还实现了音频转发和电脑网络共享，形成便于开发与演示的桌面调试环境。

![Android 12 系统运行界面](images/android12-system.png)

![我的世界试玩版实机运行](images/minecraft-demo.jpg)

## 板级验证

### DDR 训练与 eMMC 初始化

串口启动日志记录了 DDR 在 **1068 MHz、1560 MHz、2112 MHz** 频点的切换与四通道训练参数，并最终切换到 **F0：2112 MHz**。随后进入 Boot1，完成 eMMC 接口初始化，识别到 **14910 MB** 用户区，配置 **8-bit 总线**和 **200 MHz 时钟**。

| 验证内容 | 日志记录 |
| --- | --- |
| DDR 通道 | CH0–CH3 均输出训练参数 |
| DDR 最后切换频点 | F0：2112 MHz |
| eMMC 数据总线 | 8-bit |
| eMMC 时钟 | 200 MHz |
| eMMC 用户区 | 14910 MB |

[查看启动日志文本](logs/ddr-emmc-boot.txt)

<details>
<summary>展开查看 DDR 与 eMMC 启动日志</summary>

```text
ch0 ttot10
ch1 ttot10
ch2 ttot10
ch3 ttot10
CH0 rx vref:28.5%
CH1 rx vref:29.4%
CH2 rx vref:26.6%
CH3 rx vref:28.5%
change to F2: 1068MHz
ch0 ttot12
ch1 ttot12
ch2 ttot12
ch3 ttot12
CH0 rx vref:28.5%
CH1 rx vref:29.4%
CH2 rx vref:26.6%
CH3 rx vref:28.5%
change to F3: 1560MHz
ch0 ttot14
ch1 ttot14
ch2 ttot14
ch3 ttot14
CH0 rx vref:28.5%
CH1 rx vref:29.4%
CH2 rx vref:26.6%
CH3 rx vref:28.5%
change to F0: 2112MHz
ch0 ttot16
ch1 ttot16
ch2 ttot18
ch3 ttot16
stride=0x2, ddr_config=0x0
hash ch_mask0-1 0x20 0x40, bank_mask0-3 0xa00 0x1400 0x2800 0x0, rank_mask0 0x0
out
Boot1 Release Time: Oct 17 2023 17:09:54, version: 1.11
Emmc IO init.
Emmc IO init.
mmc_set_bus_width: 1
SetEmmcClk: 375000, 2, 64
mmc_switch index:183, value:0x2
mmc_switch index:185, value:0x2
SetEmmcClk: 375000, 2, 64
mmc_set_bus_width: 8
SetEmmcClk: 200000000, 0, 3
Enable PHY CLK: 200000000, timing: 9
SdmmcInit=2 0
BootCapSize=100000
UserCapSize=14910MB
FwPartOffset=2000 , 100000
UsbBoot ...150344
powerOn 152622
```

</details>

### 内存读写测试

LPDDR4X 四通道完成初始化，启动日志报告总容量 **4 GB**，初始化频点 **2112 MHz**。在系统启动后进一步使用 memtester 检查内存读写，包括随机数据、算术比较、位模式和顺序写入等测试项。

| 测试 | 截图结果 |
| --- | --- |
| 2048 MB 内存测试，1 轮 | PASS，0 failures |
| 1024 MB 内存测试，10 轮 | PASS，0 failures |

![2048 MB memtester 测试通过](images/memtester-2048mb.png)

<details>
<summary>展开查看 1024 MB × 10 轮测试结果</summary>

![1024 MB × 10 轮 memtester 测试结果](images/memtester-10-loops.png)

</details>

### DDR PHY 二维眼图验证（4224 MT/s）

2026-12-03 使用 Rockchip DDR PHY 软件二维眼图扫描验证 LPDDR4X 接口在 **2112 MHz（4224 MT/s）** 下的读写时序。第二次完整串口日志覆盖 CH0–CH3 的 **64 根 DQ、128 条读写记录**；四通道均报告 **PASS**。

| 方向 | 最小当前单 DQ 眼宽 | 最弱位 |
| --- | ---: | --- |
| RX（读） | **128.72 ps（54.37% UI）** | CH3_DQ14 |
| TX（写） | **166.58 ps（70.37% UI）** | CH1_DQ6 |

两次测试均报告四通道通过，CH3_DQ14 当前读眼分别为 67 和 68 step。进一步结合 PCB 高亮走线开展薄弱位分析。

[完整测试报告、逐通道统计、两次日志、逐位数据及 DQ14 走线截图 →](ddr-eye-validation.md)

### 六层自制板与八层香橙派 5 Plus 的 DDR 眼图对比

选取 **八层 PCB 的香橙派 5 Plus** 作为实测对照。自制核心板采用 **六层 PCB（T — GND — PWR — PWR — GND — B）**，在相同 Rockchip DDR PHY 固件（v1.24）及 **4224 MT/s** 下实现四通道读写眼图全部 **PASS**。

| 指标 | 自制六层核心板 | 香橙派八层板 | 自制板 / 对照板 |
| --- | ---: | ---: | ---: |
| 平均读眼宽 | **156.38 ps** | 169.67 ps | 92.2% |
| 平均写眼宽 | **184.06 ps** | 198.71 ps | 92.6% |
| 最小读眼宽 | 128.72 ps | 143.34 ps | 89.8% |
| 最小写眼宽 | 166.58 ps | 179.17 ps | 93.0% |

在少两层 PCB 的设计条件下，六层核心板的读写平均眼宽均达到八层对照板的九成以上，并通过相同速率的全通道扫描。该结果验证了本板的 DDR 扇出、等长及层叠设计具有实际可行性。香橙派为 8 GB 双 Rank，自制板为 4 GB 单 Rank；详细图表按 Rank 展示。

![六层自制核心板与八层香橙派 5 Plus 的读写眼宽对比](images/ddr-eye-comparison-overview.png)

[查看详细对比报告、逐通道柱状图、64 根 DQ 读写热图、时序裕量及原始日志 →](ddr-eye-orangepi5plus-comparison.md)

## 固件下载

| 系统 | 版本 | 下载 |
| --- | --- | --- |
| Android 12 | A1，修改自香橙派 5 Plus Android 12 v1.0.2 | [Android 镜像](https://github.com/555AA670/hardware-portfolio/releases/download/rk3588-firmware-20261027/Android12-core-a1-factory.zip) |
| Buildroot | F2，核心板基础固件 | [Buildroot 固件](https://github.com/555AA670/hardware-portfolio/releases/download/rk3588-firmware-20261027/Buildroot-core-f2.zip) |

下载 ZIP 解压后，使用 RKDevTool 的“升级固件”功能烧录。完整烧录会覆盖 eMMC 上原有系统和数据。

[使用说明与 SHA-256 校验值](firmware/README.md) · [固件发布页](https://github.com/555AA670/hardware-portfolio/releases/tag/rk3588-firmware-20261027)

## PCB 设计

原理图参考 Rockchip 官方 **RK3588_AIOT_REF_SCH_V10_20211228**，完成处理器、LPDDR4X、电源和接口电路的设计与板级实现。采用六层 PCB，在 **T — GND — PWR — PWR — GND — B** 叠构下完成 BGA 扇出、DDR 等长、供电分配及接口布线，并使用 **0.3/0.4 mm 免费过孔规格**实现样机制作。

### 层叠与阻抗

使用华秋 **06161HA3-1080** 层叠结构进行阻抗计算，覆盖 **50 Ω、40 Ω 单端**及 **80 Ω 差分**参数。下图给出对应的线宽、线距、参考层和介质厚度。

![六层板层叠与阻抗计算参数](images/stackup-impedance.png)

### 四层布线

以下四张图对应六层板中的四个布线层，展示 DDR 等长、处理器扇出、电源铜皮与接口走线的布置。

![布线层视图 1](images/pcb-133316.jpg)

![布线层视图 2](images/pcb-133323.jpg)

![布线层视图 3](images/pcb-133331.jpg)

![布线层视图 4](images/pcb-133339.jpg)

<details>
<summary>展开查看 DDR 部分布线</summary>

![DDR 部分布线](images/web-pcb-routing.jpg)

</details>
