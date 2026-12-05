# 同步Boost 30→36V

固件身份：SYNC-CLOSEDBOOST30V36-50K-v1。输出桥200kHz，输入桥50kHz自举刷新；10Ω运行约155s，板载估算95.1%。构建旧目标名BOOST12V24，实际参考36V。

- Core：控制、板级外设和保护源码。
- MDK-ARM：Keil工程、启动及链接脚本；Build.ps1用于独立构建。
- Monitor：匹配C#上位机。
- [对应已校验HEX](../releases/20261205/boost30-36-50k-v1.hex) · [工况验证](../docs/three-mode-validation-20261205.md) · [构建说明](../releases/20261205/README.md)

默认停波，由本人手动启动。固定试验工况，不绕过保护、禁止热插拔负载。
