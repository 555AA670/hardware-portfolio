# 2026-12-05 独立台架固件

各独立固定工况存档HEX的SHA256与本地构建清单匹配，不是自动识别负载或全电压段的通用固件。不替换历史v7资料。

| 工况及版本 | 源码及匹配上位机 | HEX |
|---|---|---|
| 48→36V Buck v14 | [工程](../../SyncClosedLoopBuck48V36) | [buck48-36-v14.hex](buck48-36-v14.hex) |
| 30→36V Boost / 10Ω | [工程](../../SyncClosedLoopBoost30V36) | [boost30-36-50k-v1.hex](boost30-36-50k-v1.hex) |
| 16→16V / 20Ω v2 | [工程](../../MixedMode16V16) | [mixed16-20ohm-v2.hex](mixed16-20ohm-v2.hex) |
| 36→36V / 20Ω v1 | [工程](../../MixedMode36V36) | [mixed36-20ohm-v1.hex](mixed36-20ohm-v1.hex) |
| 36→36V / 10Ω v1 | [工程](../../MixedMode36V36Heavy10ohm) | [mixed36-10ohm-v1.hex](mixed36-10ohm-v1.hex) |
| 36→36V / 10Ω v2，仅诊断对照 | [v1→v2差异](../../MixedMode36V36Heavy10ohm/patches/v2-vinrun-diagnostic.patch) | [mixed36-10ohm-v2-diagnostic.hex](mixed36-10ohm-v2-diagnostic.hex) |

[SHA256校验](SHA256SUMS.txt) · [固件身份及哈希](firmware-hashes.json)

工程使用Keil ARMCC5，STM32G474RBTx；共享项目的Drivers（HAL/CMSIS）。进入各工程目录运行 `Build.ps1` 可构建对应固件；Windows端运行 `dotnet build Monitor/FixedSerialMonitor.csproj -c Release` 编译匹配上位机。Boost工程的内部构建目标名沿用旧 `BOOST12V24`，但实际固件身份及参数为30V→36V。

仅由本人在已确认的台架条件下手动启动。撤去功率输入再改接负载，使用限流源及额定功率足够的电阻，不绕过保护。实际短时带载不表示连续130W热验证完成。

历史固件：[v7](../v7)。
