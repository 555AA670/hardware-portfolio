# 硬件项目作品集

展示个人硬件项目的设计与实现，涵盖电路设计、PCB 布局布线、手工焊接、系统调试和板端应用部署。

## 项目

### [RK3588 六层核心板](projects/rk3588-core-board/README.md)

基于 RK3588 和 4 GB LPDDR4X 的六层核心板，完成 PCB 设计与手工焊接。

- **设计：** BGA 扇出、DDR 等长与阻抗设计，运行 Android 12。
- **验证：** LPDDR4X 2112 MHz、1024 MB × 10 轮内存测试通过；运行 3D 游戏及 CPU / NPU 本地大模型。
- **资料：** 项目设计、调试记录和 [Android / Buildroot 固件](projects/rk3588-core-board/README.md#固件下载)。

[查看项目 →](projects/rk3588-core-board/README.md)

### [VL822 高速加隔离拓展坞](projects/high-speed-isolated-dock/README.md)

基于 VL822 的四层拓展坞，集成 3 路 USB-A 3.0、千兆网口、隔离 USB-A 和 CH347F。

- **设计：** VL822、RTL8153B-VB-CG、CH318T 和 CH347F，隔离水平 1.5 kV。
- **验证：** USB 文件复制约 331 MB/s，隔离侧约 37.2 MB/s；已记录 10 Gbps 链路协商。USB-A 连接器在 10 Gbps 下信号完整性裕量不足，CH347F 功能尚未验证。
- **资料：** PCB、原理图和硬件调试记录。

[查看项目 →](projects/high-speed-isolated-dock/README.md)

### [STM32G474 四开关 Buck-Boost 数字电源](projects/stm32g474-four-switch-buck-boost/README.md)

基于 STM32G474 HRTIM 的四开关数字电源，PCB 和元器件按 100 V 耐压、400 W 功率设计。

- **设计：** STM32 HRTIM、同步整流和等压区交错偏置调制，配套 C# 上位机、C / MATLAB 仿真。
- **验证：** Buck 48→36 V、Boost 30→36 V、混合模式 36→36 V 均完成独立 10 Ω、约 130 W 带载验证；板载估算效率分别约 96.1%、95.1%、94.8%。混合模式长时间运行受温升限制，自动跨模式切换尚未验证。
- **资料：** 源码、分工况固件、Altium 原理图与 PCB、遥测及示波器波形。

[查看项目 →](projects/stm32g474-four-switch-buck-boost/README.md)

### [SW3518S 双口快充供电板](projects/sw3518s-fast-charging-board/README.md)

基于 SW3518S 的 USB-A + USB-C 双口快充供电板，尺寸约 31.2 × 57.1 mm。

- **设计：** 同步降压与双口快充管理。
- **验证：** 已进行手机和电脑充电测试，电源输入读数分别约 29.6 W 和 59.2 W。
- **资料：** 嘉立创 EDA 工程、PCB 图片和实测照片。

[查看项目 →](projects/sw3518s-fast-charging-board/README.md)

## PCB Layout 项目

### [RK3568 + LPDDR4X + MCU 六层 ROS 机器人控制板](projects/rk3568-mcu-ros-control-board/README.md)

基于 RK3568、LPDDR4X 与 MCU 的六层控制板，面向 ROS 机器人控制。

- **设计：** 六层 PCB，包含 BGA 扇出与成组信号布线。
- **进度：** 已完成布局布线和打板，尚未焊接及上电验证。
- **资料：** 嘉立创 EDA 工程和 PCB 布线图。

[查看项目 →](projects/rk3568-mcu-ros-control-board/README.md)

### [K230 + LPDDR4 六层紧凑核心板](projects/k230-lpddr4-flight-core-board/README.md)

基于 K230 和 LPDDR4 的紧凑核心板，面向飞控应用。

- **设计：** 45 × 45 mm 六层 PCB，采用嘉立创免费工艺。
- **进度：** 已完成 PCB 布局布线。
- **资料：** 嘉立创 EDA 工程和 PCB 布线图。

[查看项目 →](projects/k230-lpddr4-flight-core-board/README.md)
