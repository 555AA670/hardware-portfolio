# 等压混合 36→36V/10Ω

固件身份：MIXED36V36-BIAS-10OHM-20261205-v1。原版主体，5.5A采样输入保护；约130W、104.5秒后温度停波。v2欠压诊断对照补丁另存。

- Core：控制、板级外设和保护源码。
- MDK-ARM：Keil工程、启动及链接脚本；Build.ps1用于独立构建。
- Monitor：匹配C#上位机。
- [对应已校验HEX](../releases/20261205/mixed36-10ohm-v1.hex) · [工况验证](../docs/three-mode-validation-20261205.md) · [构建说明](../releases/20261205/README.md)

默认停波，由本人手动启动。固定试验工况，不绕过保护、禁止热插拔负载。
