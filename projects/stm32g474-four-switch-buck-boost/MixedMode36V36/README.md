# 等压混合 36→36V/20Ω

固件身份：MIXED36V36-BIAS-20261205-v1。增加同步交接平均伏秒估算；约65W稳压验证。

- Core：控制、板级外设和保护源码。
- MDK-ARM：Keil工程、启动及链接脚本；Build.ps1用于独立构建。
- Monitor：匹配C#上位机。
- [对应已校验HEX](../releases/20261205/mixed36-20ohm-v1.hex) · [工况验证](../docs/three-mode-validation-20261205.md) · [构建说明](../releases/20261205/README.md)

默认停波，由本人手动启动。固定试验工况，不绕过保护、禁止热插拔负载。
