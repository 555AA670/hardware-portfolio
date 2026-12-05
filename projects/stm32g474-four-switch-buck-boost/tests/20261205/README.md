# 实测数据 · 2026-12-05

- [运行摘要（JSON）](bench-summary.json)：各次START后5秒到停止前统计，及起始/结束温度。
- 5份以 `-telemetry.csv` 结尾的文件：原始串口遥测值、相对时间和电压×电流计算的Pin/Pout。没有人为平滑或仪器校准。
- [16V 20Ω CH2](mixed16-20ohm)：初版v1欠压工况，不能当作v2纹波。
- [36V 20Ω CH2](mixed36-20ohm) · [36V 10Ω CH2](mixed36-10ohm)：每组包含全带宽和20MHz代表帧2（各70,000点，1GSa/s）及全部三帧统计JSON。
- [输入低侧VGS](buck48-36-q2-vgs)：DC耦合代表帧、逐帧统计及零偏置复核统计。
- [第一次10Ω启动故障前20ms轨迹](mixed36-10ohm-fault4/decoded_trace.csv)：转换后的采样值及相对时间，用户随后确认电源限流原因。
- `plot_telemetry.m`：从三种约130W工况遥测重新绘制验证图。

已排除本机私有日志路径、调试器序列号、内存转储与可执行程序。[实测报告](../../docs/three-mode-validation-20261205.md)
