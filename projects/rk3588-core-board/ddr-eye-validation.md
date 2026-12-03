# DDR 信号完整性验证｜PHY 二维眼图

[返回 RK3588 项目](README.md) · [香橙派 5 Plus 眼图实测对比（图表）](ddr-eye-orangepi5plus-comparison.md)

## 1. 测试概览

2026-12-03 对自制 RK3588 六层核心板的 LPDDR4X 接口进行两次 PHY 软件二维眼图扫描。第二次保存了从 DDR 初始化到扫描结束的完整 COM36 串口记录。该测试在不同采样延迟及 Vref 下扫描数据有效窗口，区别于示波器探头采集的模拟电压眼图；也不同于此前的系统内存压力测试。

| 测试项 | 第二次完整记录 |
| --- | --- |
| DDR 固件 | v1.24（日志头） |
| DDR 工作频率 | F0：2112 MHz，等效数据速率 4224 MT/s |
| 被测内存 | LPDDR4X，4 × 16-bit，4 × 1024 MB，总计 4096 MB；每通道 CS0（单 Rank） |
| 覆盖范围 | CH0–CH3，各 DQ0–DQ15，共 64 位 × 读写两个方向（128 条逐位统计） |
| 2D 扫描步长 | `Unit: 1893 fs`，即 1.893 ps/step |
| 单位间隔 UI | 1 / 4224 MT/s ≈ 236.74 ps |
| 工具结果 | CH0–CH3 全部 PASS；四个 `all result: pass` |
| 温度 / 电压条件 | 日志未记录实际环境温度、供电实测值及完整 PVT 条件 |

**主要结果：** 第二次扫描最窄单 DQ 当前读眼为 **CH3_DQ14：128.72 ps（54.37% UI）**；最窄单 DQ 当前写眼为 **CH1_DQ6：166.58 ps（70.37% UI）**。PHY 工具在此次条件下判定四通道全部通过。

## 2. 第二次测试：逐通道读写眼宽

统计采用 `cs0 RD/WR` 的 `cur eye` → `range`（当前扫描 Vref 下的有效水平窗口），而非每位各自的 `max eye`（最佳 Vref 下的最大窗口），也不混用初始化阶段的 RD/WR training range。宽度 = `right − left`，以 1.893 ps/step 换算，百分比以 UI 为分母；平均值由每组 16 位整数 step 直接计算。日志 `min dq` 只打印一个索引，表中也列出并列最小值。

| 通道 | 方向 | 最窄 DQ | 最小 step / ps | 平均 ps | 最大 ps | 16 位共同当前眼宽 step / ps | 结果 |
| --- | --- | --- | ---: | ---: | ---: | ---: | --- |
| CH0 | RX / 读 | DQ14 | 78 / 147.65 | 157.47 | 170.37 | 72 / 136.30 | PASS |
| CH0 | TX / 写 | DQ9 / DQ13 | 92 / 174.16 | 185.28 | 196.87 | 89 / 168.48 | PASS |
| CH1 | RX / 读 | DQ4 / DQ13 | 77 / 145.76 | 159.49 | 181.73 | 72 / 136.30 | PASS |
| CH1 | TX / 写 | DQ6 | 88 / 166.58 | 179.72 | 193.09 | 83 / 157.12 | PASS |
| CH2 | RX / 读 | DQ5 | 74 / 140.08 | 157.47 | 174.16 | 68 / 128.72 | PASS |
| CH2 | TX / 写 | DQ4 | 91 / 172.26 | 186.34 | 196.87 | 89 / 168.48 | PASS |
| CH3 | RX / 读 | DQ14 | 68 / 128.72 | 151.09 | 177.94 | 68 / 128.72 | PASS |
| CH3 | TX / 写 | DQ10 | 90 / 170.37 | 184.92 | 202.55 | 83 / 157.12 | PASS |

共同眼宽来自各方向的 `all dq` 扫描（对同一组 DQ 的公共窗口），不是逐位最小值或平均值。完整的 [128 条逐位数据 CSV](logs/ddr-eye-run2-per-dq.csv) 另列出当前/最佳 Vref、左右边界、中心位置、当前/最大宽度和单位换算，便于复核。

### 时序裕量与工具判据

本次日志打印 `margin: rx:23-8,tx:20-18`。在当前 Vref 下比较日志的正向边界（right，setup 侧）与负向边界绝对值（−left，hold 侧）：

| 方向 | 扫描要求（setup / hold） | 64 位最小实测正向边界 | 64 位最小实测负向边界绝对值 | 两侧最小额外余量（正 / 负） |
| --- | --- | --- | --- | --- |
| RX | 23 / 8 step（43.54 / 15.14 ps） | 32 step（60.58 ps） | 33 step（62.47 ps） | 9 / 25 step（17.04 / 47.33 ps） |
| TX | 20 / 18 step（37.86 / 34.07 ps） | 41 step（77.61 ps） | 39 step（73.83 ps） | 21 / 21 step（39.75 / 39.75 ps） |

各侧最小值可能来自不同 DQ；以上为本次 PHY 工具的水平时序判据，四通道均 PASS。

## 3. 样机上不同来源 DRAM 的对比

串口逐通道 MR5 寄存器显示 CH0/CH1 = `0x13`（长鑫 CXMT），CH2/CH3 = `0x01`（Samsung）。以下按晶圆厂商 ID 分组，各统计 32 位当前眼宽。

| MR5 分组 | RX 最小 / 平均 | TX 最小 / 平均 | 初始 RX Vref | 初始 TX Vref | 扫描当前 RX / TX Vref |
| --- | ---: | ---: | --- | --- | --- |
| 长鑫 CXMT（CH0/1，0x13） | 145.76 / 158.48 ps | 166.58 / 182.50 ps | 28.5% / 29.4% | 21.8% / 21.8% | CH0 28.5% / 22.8%；CH1 29.4% / 22.2% |
| Samsung（CH2/3，0x01） | 128.72 / 154.28 ps | 170.37 / 185.63 ps | 26.6% / 27.4% | 29.8% / 26.8% | CH2 27.4% / 31.2%；CH3 27.4% / 26.4% |

本板长鑫通道读取窗口略占优，Samsung 通道写入窗口略占优，均通过测试。初始训练打印 CH0/CH1 `ttot16`、CH2/CH3 `ttot18`。

## 4. 第一次测试摘录及复测对比

第一次的串口文本只保留了从一个 TX 扫描段中途开始至四通道结束的内容：后续明确标有 CH2、CH3；其前紧邻 CH2 的 `cs0 WR` 摘要按顺序暂归 CH1，因缺失通道头未独立确认。CH0 两个方向及 CH1 RX 无逐位汇总，第一次日志头、频率和 `Unit` 也缺失。因此只列可核验的 step，不将第二次的 ps/step 套用于第一次。第一次末尾仍明确报告 `all dq eye scan done` 及 CH0–CH3 `pass`。

| 通道 / 方向 | 第一次最小 step（DQ） | 第一次平均 step | 第二次最小 step（DQ） | 第二次平均 step |
| --- | ---: | ---: | ---: | ---: |
| CH0 / RX | — | — | 78 (DQ14) | 83.19 |
| CH0 / TX | — | — | 92 (DQ9 / DQ13) | 97.88 |
| CH1 / RX | — | — | 77 (DQ4 / DQ13) | 84.25 |
| CH1（按顺序推定） / TX | 88 (DQ0) | 96.94 | 88 (DQ6) | 94.94 |
| CH2 / RX | 76 (DQ14) | 84.06 | 74 (DQ5) | 83.19 |
| CH2 / TX | 90 (DQ4) | 98.62 | 91 (DQ4) | 98.44 |
| CH3 / RX | 67 (DQ14) | 79.62 | 68 (DQ14) | 79.81 |
| CH3 / TX | 90 (DQ11) | 99.19 | 90 (DQ10) | 97.69 |

两次均报告四通道 PASS。CH3_DQ14 RX 两次均为 CH3 最弱位，当前眼宽分别为 67、68 step，结果相近。

## 5. CH3_DQ14 最弱读眼分析

| 参数 | 第一次摘录 | 第二次完整日志 |
| --- | ---: | ---: |
| 当前 Vref（扫描标记） | 27.4% | 27.4% |
| 当前眼宽 | 67 step | 68 step / 128.72 ps |
| 最大眼宽 | 69 step | 70 step / 132.51 ps |
| 最佳眼宽 Vref | 26.6% | 26.6% |
| 当前左边界 | −33 step | −36 step / −68.15 ps |
| 当前右边界 | +34 step | +32 step / +60.58 ps |
| 当前中心（midd） | 0 step | −2 step |
| 当前写眼（同一位） | 99 step | 98 step / 185.51 ps |

第二次 CH3_DQ14 的当前 RX 眼宽为 54.37% UI；相对本次 23/8 step 的左右时序要求仍有正向 9 step、负向 28 step 的余量。该位在同通道 DQ8–DQ15 这组中比其他 7 位平均值（147.38 ps）小约 12.66%。CH3 RX DQ0–DQ7 平均 157.12 ps，DQ8–DQ15 平均 145.05 ps，后半组整体较窄。因此除单根 DQ 外，应一起检查 DQS1、同组布线及参考面。第二次该位 TX 当前宽度约 78.36% UI，并非全板的最弱写眼。

### PCB 高亮走线（候选对应网络）

![疑似 CH3_DQ14 的 PCB 候选走线高亮，紫色线包含蛇形等长和长距离平行路由](images/ddr-dq14-pcb-highlight.webp)

- **可见现象：** 高亮线有紧凑蛇形等长段及较长的平行路由；截图底部焊盘标记看起来为 A21，网络标签疑似以 `DDR_CH1_DQ14_B` 命名，但原图分辨率有限。
- **器件球位：** Rockchip RK3588 Datasheet Rev 1.9 §2.6，表 2-1 显示 SoC 信号 `DDR_CH1_DQ14_D` 位于 A21。
- **候选映射：** CH3 → SoC DDR_CH1_D → A21；PCB 的 `_B` 后缀可能来自 DRAM 侧命名。后续通过原理图、网络表及 DQ 交换/PHY 配置确认映射。
- **走线优化方向：** 检查蛇形段自耦合和平行线串扰、过孔及参考面连续性、DQ/DQS 实际传播延迟差；结合进一步测量定位原因。

## 6. 验证边界及后续计划

六层自制核心板在 LPDDR4X 2112 MHz（4224 MT/s）下完成全部 64 根 DQ 的 PHY 读写扫描，四通道通过，且与八层香橙派对照板的平均眼宽接近。后续优先优化 CH3 同组走线与参考面，并开展宽温、供电和长期负载验证。系统 memtester 记录见[项目板级验证](README.md#内存读写测试)。

## 7. 数据归档与复核依据

| 文件 | 内容 |
| --- | --- |
| [第二次完整原始串口日志](logs/COM36-ddr-eye-20261203-133342-297.log) | 从训练、厂家 ID、频点至四通道 2D 眼图；原始字节保留（含终端退格和末尾 NUL，网页可能需点击 Raw/下载查看） |
| [第二次逐位 CSV](logs/ddr-eye-run2-per-dq.csv) | 128 行（4 × 16 × 2），与原始 `cur eye`、`max eye` 和 Vref 逐位交叉核对 |
| [第一次串口粘贴摘录](logs/ddr-eye-run1-pasted-excerpt.txt) | 用户补充的原始文本片段，保留终端长空格及未完整开头；非完整日志 |
| [第一次逐位 CSV（摘录）](logs/ddr-eye-run1-per-dq-excerpt.csv) | 80 行（5 个可用的通道/方向摘要），CH1 WR 标有顺序推定，未填缺失数据 |
| [PCB 高亮原图](images/ddr-dq14-pcb-highlight.webp) | 用户提供的 image(3).webp，原样归档 |

原始第二次日志 SHA-256：`f4282b50b4953084a59eb3c404056e595d39be40f2600d6fa0a2d4753b7bd66b`。第一次粘贴摘录 SHA-256：`bb078f7624690c86ca544b623e418d02158a822cc1fc2c6ac9a8749f85e33eb3`。PCB 原图 SHA-256：`a9bc6bcfdf01186b5fac90fe0fb0a8b96dbe44b95f0d47e6dfa2bbd8ccd2498a`。公开前检查了串口文本和截图，未见用户账号、凭据、设备唯一身份、个人路径或联系方式；不发布未开源的 PCB 工程或测试固件。

参考资料：

- [Rockchip RK3588 Datasheet Rev 1.9](https://files.seeedstudio.com/wiki/reComputer_RK/Documents/recomputer_rk3588/Rockchip-RK3588-Datasheet-V1.9-20241212.pdf#page=21)，§2.6 表 2-1：SoC 信号与球位。
- [Rockchip DDR Develop Guide](https://lo01.g77k.com/aeb/docs/en/Common/DDR/Rockchip_Developer_Guide_DDR_EN.pdf#page=46)，§25.3–25.4：MR5 厂商 ID 的含义与 LPDDR4 对照表。
- [Rockchip rkbin DDR bin tool user guide](https://github.com/rockchip-linux/rkbin/blob/master/tools/ddrbin_tool_user_guide.txt)：RK3588 DDR 2D eye scan 配置相关说明。
