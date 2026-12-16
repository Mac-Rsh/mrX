# Windows 平台适配

面向 Windows 主机仿真开发与单元测试的平台包，提供低分辨率与高分辨率时钟、中断临界区、
延迟中断线程、诊断输出以及 UART、Flash、GPIO、ADC、CAN、I2C、SPI 仿真驱动。

外设仿真驱动可通过 HardTree（`.hts`）的 `compatible` 自动实例化，也可以通过
`<mrX/platform/mr_platform.h>` 提供的 `mr_sim_*` 接口在 C 测试中直接创建、注入输入和检查状态。

| Kconfig                       | 说明                                                                                                |
|-------------------------------|-----------------------------------------------------------------------------------------------------|
| `MR_USE_WIN`                  | 固定启用                                                                                            |
| `MR_USE_WIN_IRQ_DEFER_HOOK`   | 启用宿主线程驱动的延迟中断执行（依赖 `MR_USE_IRQ_DEFER`）                                           |
| `MR_USE_WIN_UART_TCP`         | 启用 UART 的 Winsock2 TCP 监听后端（默认 `y`，MinGW 需链接 `-lws2_32`，MSVC 自动链接 `ws2_32.lib`） |
| `MR_CFG_WIN_UART_RX_BUF_SIZE` | 每实例 RX 环形缓冲区大小（字节），默认 4096；内存模式的 TX 环形缓冲区使用相同大小                   |

## 安装与构建

1. 在包含 `scripts/__main__.py` 的 mrX 目录安装平台，并通过 Kconfig 启用所需驱动。

   ```powershell
   python ./scripts platform install -i ./arch/win/install.toml
   python ./scripts kconfig
   ```

2. 使用 HardTree 实例时，添加对应的 `.hts` 节点，并用 `htc -i` 生成
   `mr_hardgen.h`。
   将框架源码和安装后的 `platform/`
   纳入构建，具体步骤见 [mrX 接入指南](../../document/usage.md)。
   使用 MinGW / GCC 且启用 `MR_USE_WIN_UART_TCP` 时，在链接参数中加入 `-lws2_32`。

低分辨率时钟由宿主线程按 `MR_CFG_TICK_PER_SECOND` 推进，使用 Windows 可等待计时器等待
下一节拍。启用 `MR_USE_CLOCK_HIRES` 时，高分辨率时钟用 Unix 时间建立初值，再通过
`QueryPerformanceCounter` 累计经过时间。诊断和断言输出到 `stdout`，断言失败时刷新输出并
结束进程。

启用 `MR_USE_TRACE` 时，默认 `mr_port_trace()` 丢弃收到的跟踪事件。

## UART

`win,uart` 支持三种工作模式：

- **Stdio 模式（默认，`MR_SIM_UART_MODE_STDIO`）**：`write` 输出到 `stdout`
  并立即刷新，后台线程非阻塞读取 `stdin` 到接收环形缓冲并上报
  `MR_UART_WAIT_RX_READY`。
- **TCP 监听模式（`MR_SIM_UART_MODE_TCP`）**：自动监听 `host:port`（默认 `127.0.0.1`
  ），接受调试终端等主机工具直连，断线后自动接受下一次重连；`port = 0`
  时由系统分配临时端口，可通过 `mr_sim_uart_tcp_port()` 查询。
- **内存缓冲模式（`MR_SIM_UART_MODE_MEM`）**：纯内存收发环形缓冲，配合
  `mr_sim_uart_rx_push()` / `mr_sim_uart_tx_pop()` 在单元测试中无阻塞验证协议栈。

TX stream 完整写入后才上报完成。内存模式下，请求超过发送环形缓冲容量时返回
`-MR_ERANGE`，当前可用空间不足时返回 `-MR_EAGAIN`，这两种情况下均不入队。
Stdio 或 TCP 返回短写时，TX stream 返回 `-MR_EIO`，可通过
`mr_uart_tx_stream_offset()` 查询后端报告的已写入字节数。

HardTree 属性（均可选）：

| 属性       | 默认值        | 说明                                        |
|------------|---------------|---------------------------------------------|
| `win,port` | `0`           | 非 0 时自动启用 TCP 监听模式并绑定该端口    |
| `win,host` | `"127.0.0.1"` | TCP 监听地址                                |
| `win,mode` | 自动推导      | 显式指定模式（`0`=stdio，`1`=tcp，`2`=mem） |

以下节点显式选择 TCP 模式，由系统分配监听端口。

```dts
uart_sim: uart-sim {
    compatible = "win,uart";
    status = "okay";
    win,mode = <1>;
    win,port = <0>;
};
```

## Flash

`win,flash` 使用宿主文件持久化模拟 NOR Flash：

- **真实擦写规则**：新建或扩容文件自动以 `erased_byte`（默认 `0xFF`）填充；`erase`
  强制 `erase_size` 对齐；`program` 强制 `program_size` 对齐且不隐式擦除——`0xFF`
  擦除态下只允许 `1 -> 0` 位翻转，`strict = MR_TRUE` 时非法 `0 -> 1` 编程返回
  `-MR_EIO`。
- **掉电注入**：`mr_sim_flash_power_loss_arm()` 跳过 `op_countdown` 次写/擦除，
  随后在下一次操作中仅尝试处理前 `partial_bytes` 字节。触发后释放模拟器锁，再调用可选回调；
  如果回调返回或未注册回调，操作返回 `-MR_EIO`。

HardTree 属性（均可选）：

| 属性               | 默认值            | 说明                   |
|--------------------|-------------------|------------------------|
| `win,path`         | `"win_flash.bin"` | 宿主文件路径           |
| `win,size`         | 256 KiB           | 模拟容量               |
| `win,erase_size`   | 4096              | 擦除粒度（字节）       |
| `win,program_size` | 4                 | 编程粒度（字节）       |
| `win,page_size`    | 256               | 报告的页大小（字节）   |
| `win,erased_byte`  | `0xFF`            | 擦除值                 |
| `win,strict`       | `MR_TRUE`         | 拒绝违反编程规则的写入 |

## GPIO 与 ADC

`win,gpio` 和 `win,adc` 均基于内存状态表实现，并开放测试辅助函数：

- **GPIO**：`mr_sim_gpio_init()`、`mr_sim_gpio_set()`、`mr_sim_gpio_get()`、
  `mr_sim_gpio_port_set()`、`mr_sim_gpio_port_get()`。调用 `mr_sim_gpio_set()`
  改变输入电平时，会自动按引脚配置的 `MR_GPIO_MODE_IRQ_*` 条件触发
  `MR_GPIO_WAIT_EXTI` 事件。
- **ADC**：`mr_sim_adc_init()`、`mr_sim_adc_set()`、`mr_sim_adc_get()`、
  `mr_sim_adc_set_millivolt()`，启用 `MR_USE_DRIVER_ADC_STREAM` 时还提供
  `mr_sim_adc_stream_step()` 用于步进流采样并触发 `HALF`/`FULL` 事件。

## CAN

`win,can` 和 `mr_sim_can_init()` 创建的控制器初始为停机状态。调用 `mr_can_configure()`
设置非零波特率后启用。接收前用 `mr_can_filter_add()` 添加过滤器，订阅通知时用
`mr_can_event_attach()` 挂接等待者，并用 `mr_can_event_enable()` 开启对应事件。

- **正常模式**：`mr_sim_can_rx_push()` 注入一帧，入队返回 `1`，被过滤返回 `0`。
  `mr_sim_can_tx_pop()` 按提交顺序取出一帧并完成发送，空队列返回 `0`。
- **静默模式**：允许注入接收帧，发送返回 `-MR_EPERM`。
- **内部回环**：发送时立即经过接收过滤器并完成发送，无需调用 `mr_sim_can_tx_pop()`。
- **外部回环**：调用 `mr_sim_can_tx_pop()` 时将取出的帧送入接收过滤器。

收发队列各容纳 16 帧，过滤器有 16 个槽位。发送队列满时返回 `-MR_EAGAIN`；
接收队列满时丢弃新帧并按需上报 `MR_CAN_WAIT_RX_OVERFLOW`。取消、停机或删除驱动时，
已开启 `MR_CAN_WAIT_TX_ERROR` 的控制器逐帧回传被中止帧的 `marker`。
测试应将配置和停机与帧注入、取出操作串行化。

启用 `MR_USE_DRIVER_CAN_FD` 后，设置 `fd = 1` 可收发 CAN-FD 帧，使用 BRS 时还需
配置非零 `data_bitrate`。

## SPI 与 I2C

`win,spi` 和 `win,i2c` 提供虚拟主机总线。测试代码可以把器件回调挂到指定片选或地址，
应用侧仍通过标准 `mr_spi_*` / `mr_i2c_*` API 访问：

- **I2C**：`mr_sim_i2c_attach()` / `mr_sim_i2c_detach()`，内置即用型假 EEPROM
  `mr_sim_i2c_eeprom_attach()`（支持 1/2 字节地址、写与 repeated-START 随机读，未挂载地址返回
  `-MR_ENOENT` 模拟 NACK）。
- **SPI**：`mr_sim_spi_attach()` / `mr_sim_spi_detach()`，内置即用型假 EEPROM
  `mr_sim_spi_eeprom_attach()`（支持 WREN/WRDI/RDSR/READ/WRITE 指令，未挂载片选
  MISO 返回 `0xFF`）。
