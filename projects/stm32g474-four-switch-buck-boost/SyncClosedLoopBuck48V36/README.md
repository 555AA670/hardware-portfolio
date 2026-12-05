# 同步Buck 48→36V v14

固件身份：SYNC-CLOSEDBUCK48V36-20261205-v14-FINEPI。150kHz输入桥、50kHz按需输出桥刷新、细分电压PI；10Ω运行约210s，板载估算96.1%。

- Core：控制、板级外设和保护源码。
- MDK-ARM：Keil工程、启动及链接脚本；Build.ps1用于独立构建。
- Monitor：匹配C#上位机。
- [对应已校验HEX](../releases/20261205/buck48-36-v14.hex) · [工况验证](../docs/three-mode-validation-20261205.md) · [构建说明](../releases/20261205/README.md)

默认停波，由本人手动启动。固定试验工况，不绕过保护、禁止热插拔负载。
