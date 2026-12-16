# 芯片厂商适配（Arch）

`document/arch/` 存放芯片厂商级的平台适配规范（目录分层、HardTree 命名与 SDK
接入约定）；具体芯片系列的运行期行为、外设支持范围与限制随源码放在
`arch/<vendor>/<target>/README.md`。

## 厂商与目标列表

| 厂商 / 目标         | 适配规范             | 芯片运行期说明                                             |
|---------------------|----------------------|------------------------------------------------------------|
| ST（STM32）         | [st.md](st/st.md)    | [stm32/README.md](../../arch/st/stm32/README.md)           |
| WCH（CH32）         | [wch.md](wch/wch.md) | [ch32/README.md](../../arch/wch/ch32/README.md)            |
| Xilinx（Zynq-7000） | —                    | [zynq7000/README.md](../../arch/xilinx/zynq7000/README.md) |
| Windows（Host）     | —                    | [win/README.md](../../arch/win/README.md)                  |

## 相关文档

- 平台安装规范与 `mr_port_*` 通用契约见 [平台移植层](../platform/platform.md)。
-

平台包安装、查看与卸载工具见 [platform 命令文档](../scripts/platform/platform.md)。

- 外设驱动后端移植指南见 [设备驱动总览](../drivers/README.md)。
