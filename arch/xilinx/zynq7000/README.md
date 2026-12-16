# Zynq-7000 平台适配

本平台面向 **CPU0 的 classic Vitis Standalone BSP**。板级工程负责启动代码、向量表、PS
时钟、MIO/EMIO
复用和所需的 PL 配置。mrX 接管 GIC 的 IRQ 异常入口、Cortex-A9 私有定时器和绑定到
mrX 的外设；不要再用
BSP 驱动并行操作这些资源。同一外设的调用由上层串行化。本平台不提供 SDT、AMP
或多核协同支持。

## 接入 BSP

CI 使用 AMD/Xilinx 发布的 ZedBoard CPU0 classic BSP 头文件检查平台编译（PR、push
与默认手动运行使用固定版本，每日定时与 `--upstream-sdk` 检查官方仓库默认分支最新
`HEAD`）；本地命令见 [CI 说明](../../../ci/README.md#4-芯片平台编译检查)。

1. 在包含 `scripts/__main__.py` 的 mrX 目录安装平台并生成配置：

   ```powershell
   python ./scripts platform install -i ./arch/xilinx/zynq7000/install.toml
   python ./scripts kconfig
   ```

2. 将框架源码和安装后的 `platform/` 纳入板级工程，使用该工程生成的 BSP
   头文件和库。启用片上驱动时，按
   实际资源添加 HardTree 节点，使用 `htc -i` 生成 `mr_hardgen.h`。`xlnx,device-id`
   是 BSP 查找表中的
   设备 ID，不是外设基址或 IRQ 号。
3. 对板级 GNU ld 脚本运行 `python ./scripts sections -i <脚本路径>`，收集 mrX
   注册段，保留 BSP
   的向量表和内存布局。板级初始化完成后调用 `mr_user_init()`。

平台固定启用 `MR_USE_ZYNQ7000` 并选择 `MR_USE_IRQ`。Zynq 的
`MR_CFG_IRQ_TABLE_SIZE` 默认 96；旧配置
若已显式设值，须确保表项数不小于 BSP 的 `XSCUGIC_MAX_NUM_INTR_INPUTS`。GIC
的共享外设中断（SPI）仅
支持高电平和上升沿，SGI/PPI 的触发设置由硬件固定。

平台入口先初始化 GIC 和 BSP 全局定时器，再开启本地 IRQ。全局定时器须使用零预分频，以
CPU 时钟的一半
运行；mrX 不清零该计数器。低分辨率时钟在内核初始化后注册私有定时器 IRQ 并启动，按
`MR_CFG_TICK_PER_SECOND` 更新；高分辨率时钟由 `MR_USE_CLOCK_HIRES`
启用，忙等同样使用全局定时器。
运行期间不要重置、停用全局定时器或改变其时基。

## 诊断输出与跟踪

`mr_port_output()` 仅使用 BSP 的 `STDOUT_BASEADDRESS` 指定的 PS UART（UART0 或
UART1），沿用 BSP 的
串口配置。该 UART 不可再绑定为 mrX 通用 UART。未选用 PS UART 时，非空输出返回
`-MR_ENODEV`；FIFO
轮询到上限时返回短写计数，尚未写入任何字节时返回 `-MR_ETIMEDOUT`。断言先屏蔽本地
IRQ，再尝试输出并停机。

启用 `MR_USE_TRACE` 时，默认 `mr_port_trace()` 丢弃收到的跟踪事件。

## 片上驱动

只为板级工程实际提供的资源启用驱动并声明节点，不预设板卡、引脚、电气参数或设备 ID。

| Compatible              | HardTree 属性                                                       | 支持范围                                                                                                                                                                                                              |
|-------------------------|---------------------------------------------------------------------|-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `xlnx,zynq7000-uart`    | `xlnx,device-id`                                                    | 轮询收发，支持 `RX_READY` 和 `RX_ERROR`；6/7/8 位，无硬件流控。保留 BSP 控制台所用 UART。                                                                                                                             |
| `xlnx,zynq7000-gpio`    | `xlnx,bank`；可选 `exist-mask`、`invert-mask`                       | bank 0–3，bank 1 仅 22 位；MIO 7/8 仅输出。支持边沿及电平事件，电平事件触发后须显式重使能；GPIO 各 bank 共用一个控制器 IRQ。                                                                                          |
| `xlnx,zynq7000-ttc`     | `xlnx,device-id`                                                    | 每节点对应一个 TTC 计数器，周期单位 ns；支持周期及软件单次模式，单次模式在首次间隔 IRQ 停表。                                                                                                                         |
| `xlnx,zynq7000-scu-wdt` | 无 Zynq 专用属性                                                    | CPU0 的单一 SCU watchdog，支持启动、喂狗、停止；超时单位 ms，不支持喂狗窗口和预超时通知。不接管 BSP 已启动的 watchdog。                                                                                               |
| `xlnx,zynq7000-spi`     | `xlnx,device-id`                                                    | 主机轮询，8 位、MSB 优先，支持模式 0–3 和硬件片选 0–2；一组消息保持片选，缺少发送字节时发送 `0xff`。                                                                                                                  |
| `xlnx,zynq7000-i2c`     | `xlnx,device-id`                                                    | 主机轮询，7/10 位地址，最高请求速率 400 kHz。单条消息限一个 FIFO（16 字节）；支持写后重复起始与独立零长度写地址探测（地址 NACK 返回 `-MR_ENOENT`），不支持读消息维持 HOLD 或零长度读。`clock_rate = 0` 停用驱动传输。 |
| `xlnx,zynq7000-xadc`    | `xlnx,device-id`、`xlnx,dclk-hz`、`exist-mask`；可选 `ref-internal` | 12 位原始码、无过采样，样本按 16 位写入；支持 VP/VN、VAUX 和实现列出的内部监测通道。差分仅适用于外部输入；温度和内部电源原始码须按对应通道的 XADC 规则换算。                                                          |

外设的可用引脚、实际输入时钟和硬件片选布线由板级设计与 BSP 决定。平台没有提供上述驱动的
DMA/stream 后端。
