# 等压混合 16→16V/20Ω

固件身份：MIXED16V16-BIAS-20261205-v2-HEADROOM。交错偏置，两桥150kHz，Q1上限88%、Q4上限18%；v2实测16.00V。

- Core：控制、板级外设和保护源码。
- MDK-ARM：Keil工程、启动及链接脚本；Build.ps1用于独立构建。
- Monitor：匹配C#上位机。
- [对应已校验HEX](../releases/20261205/mixed16-20ohm-v2.hex) · [工况验证](../docs/three-mode-validation-20261205.md) · [构建说明](../releases/20261205/README.md)

默认停波，由本人手动启动。固定试验工况，不绕过保护、禁止热插拔负载。
