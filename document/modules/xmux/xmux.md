# 轻量链路复用器（XMux）

面向调试链路扩展的轻量成帧与优先级多路复用模块。可在单条物理字节流（UART、USB-CDC、TCP
等）上汇聚 GDB、Shell、RPC、XTrace、Log 等多路逻辑字节流。每通道独立静态 TX
`mr_fifo_t`，按严格优先级选择下一帧，MTU 限制单帧占用时间。模块全静态零堆运行，内置流式
COBS 成帧、可选 CRC16/CRC32 校验、错帧自动重同步与 `-MR_EAGAIN` 续发机制。

| 项目   | 说明                                                                                                              |
|--------|-------------------------------------------------------------------------------------------------------------------|
| 功能宏 | `MR_USE_MODULE_XMUX`                                                                                              |
| 头文件 | `<mrX/modules/xmux/mr_xmux.h>`                                                                                    |
| 依赖   | [对象系统](../../kernel/object.md)、[环形缓冲 FIFO](../../kernel/fifo.md)、[基础工具](../../kernel/foundation.md) |
| 测试   | `test/modules/xmux/xmux.c`                                                                                        |

## 配置

| 配置项                     | 类型 | 默认值 | 说明                                   |
|----------------------------|------|--------|----------------------------------------|
| `MR_USE_MODULE_XMUX`       | bool | n      | 启用 XMux 链路成帧与优先级多路复用模块 |
| `MR_USE_MODULE_XMUX_CRC16` | bool | y      | 启用 CRC-16/CCITT-FALSE 帧完整性校验   |
| `MR_USE_MODULE_XMUX_CRC32` | bool | y      | 启用 CRC-32（IEEE 802.3）帧完整性校验  |

## 快速上手

```c
#include <mrX/modules/xmux/mr_xmux.h>
#include <mrX/drivers/uart/mr_uart.h>

/* 1. 全静态零堆缓冲：线缆单帧 MTU=48B，各通道按需配置独立 TX FIFO */
static mr_uint8_t wire_tx_buf[MR_XMUX_TX_BUF_SIZE(48)];
static mr_uint8_t wire_rx_buf[MR_XMUX_RX_BUF_SIZE(64)];
static mr_uint8_t shell_tx_fifo[128];
static mr_uint8_t trace_tx_fifo[1024];
static mr_uint8_t log_tx_fifo[512];

static mr_xmux_t uart_mux;
static mr_xmux_ch_t ch_shell;
static mr_xmux_ch_t ch_trace;
static mr_xmux_ch_t ch_log;

/* 2. 板级钩子：检查 UART 发送队列和移位寄存器是否均已排空，
 * 并提供可从中断调用的发送任务唤醒函数。 */
extern mr_bool_t app_uart_tx_drained(mr_driver_t *drv);
extern void app_uart_schedule_tx(void);

static mr_ssize_t uart_link_send(void *priv, const mr_uint8_t *data,
                                 mr_size_t len) {
    return mr_uart_write((mr_driver_t *)priv, data, len);
}

static mr_err_t uart_link_flush(void *priv) {
    return app_uart_tx_drained((mr_driver_t *)priv) ? 0 : -MR_EAGAIN;
}

static void uart_link_kick(void *priv) {
    (void)priv;
    app_uart_schedule_tx();
}

static const mr_xmux_ops_t uart_link_ops = {
    .send = uart_link_send,
    .flush = uart_link_flush,
    .tx_kick = uart_link_kick,
};

/* 3. 各逻辑通道独立接收回调（在内部锁外执行） */
static void on_shell_rx(mr_xmux_ch_t *ch, const mr_uint8_t *data,
                        mr_size_t len, void *priv) {
    (void)ch;
    (void)priv;
    /* 将字节喂给 Shell 输入解析器，可直接调用 mr_xmux_ch_write() 回显 */
    (void)data;
    (void)len;
}

void app_xmux_init(mr_driver_t *uart_drv) {
    mr_xmux_config_t cfg = MR_XMUX_CONFIG_DEFAULT;
    mr_xmux_ch_config_t ch_cfg = MR_XMUX_CH_CONFIG_DEFAULT;

    cfg.ops = &uart_link_ops;
    cfg.priv = uart_drv;
    cfg.tx_buf = wire_tx_buf;
    cfg.tx_buf_size = sizeof(wire_tx_buf);
    cfg.rx_buf = wire_rx_buf;
    cfg.rx_buf_size = sizeof(wire_rx_buf);
    cfg.mtu = 48;
    cfg.crc = MR_XMUX_CRC_DEFAULT;
    mr_xmux_init(&uart_mux, &cfg);

    /* Shell（自定义通道 ID=1）：高优先级，优先于未开始发送的后台帧 */
    ch_cfg.id = 1U;
    ch_cfg.prio = MR_XMUX_PRIO_HIGH;
    ch_cfg.tx_buf = shell_tx_fifo;
    ch_cfg.tx_buf_size = sizeof(shell_tx_fifo);
    ch_cfg.rx_entry = on_shell_rx;
    mr_xmux_ch_init(&ch_shell, &ch_cfg);
    mr_xmux_register(&uart_mux, &ch_shell);

    /* XTrace（自定义通道 ID=3）：普通优先级 */
    ch_cfg.id = 3U;
    ch_cfg.prio = MR_XMUX_PRIO_NORMAL;
    ch_cfg.tx_buf = trace_tx_fifo;
    ch_cfg.tx_buf_size = sizeof(trace_tx_fifo);
    ch_cfg.rx_entry = MR_NULL;
    mr_xmux_ch_init(&ch_trace, &ch_cfg);
    mr_xmux_register(&uart_mux, &ch_trace);

    /* Log（自定义通道 ID=4）：低优先级，满缓冲时自动尽力写入并计数丢弃，不阻塞业务 */
    ch_cfg.id = 4U;
    ch_cfg.prio = MR_XMUX_PRIO_LOW;
    ch_cfg.tx_buf = log_tx_fifo;
    ch_cfg.tx_buf_size = sizeof(log_tx_fifo);
    ch_cfg.rx_entry = MR_NULL;
    mr_xmux_ch_init(&ch_log, &ch_cfg);
    mr_xmux_register(&uart_mux, &ch_log);
}

/* 4. 非阻塞入队。若从中断调用，板级唤醒函数也必须适用于中断。 */
void app_log_write(const void *buf, mr_size_t len) {
    mr_xmux_ch_write(&ch_log, buf, len);
}

/* 5. 由发送任务调用；UART 可写或发送完成时再次唤醒任务。 */
void app_tx_service(void) {
    mr_xmux_tx_poll(&uart_mux);
}

/* 6. 物理流接收分片喂入 */
void app_on_uart_rx(const mr_uint8_t *chunk, mr_size_t len) {
    mr_xmux_input(&uart_mux, chunk, len);
}
```

## 核心机制与约束

### 优先级仲裁与 MTU 切片

```text
  ch_gdb   (prio=0, CRITICAL) ---> [ tx_fifo ] --+
  ch_shell (prio=1, HIGH)     ---> [ tx_fifo ] --+--> Priority Scan --> [ wire_tx_buf (MTU) ] --> ops->send()
  ch_trace (prio=2, NORMAL)   ---> [ tx_fifo ] --+    (sorted list)     COBS + CRC + EAGAIN
  ch_log   (prio=3, LOW)      ---> [ tx_fifo ] --+
```

- **有序优先级链表**：`mr_xmux_register()` 按 `prio` 升序插入 `mux->channels`
  （数值越小优先级越高）。每帧完成后，从头选择第一个非空通道。同优先级先注册者先发；高优先级持续积压时，低优先级通道可能一直得不到服务。
- **MTU 切片与 UART 发送门控**：每次从通道 FIFO 认领最多 `mtu` 字节（跨回绕时最多两段），直接编码到
  `wire_tx_buf`。如果 `flush` 在当前帧物理发送完成前返回 `-MR_EAGAIN`，XMux
  不会把下一帧提前排进 UART。此时 `MTU = 48 B`、CRC16、115200 baud / 8N1 的一帧约占线
  4.7 ms，这是 Shell 等待一个在途低优先级帧的时间，不含任务唤醒、Shell
  自身排队或更高优先级流量。省略 `flush` 时，优先级仅决定 XMux 提交给驱动的顺序。
- **非阻塞尽力写入**：`mr_xmux_ch_write()` 返回实际写入字节数（`0..len`），未接收部分计入
  `ch->tx_drop` 与 `mux->stats.tx_drop`。Shell 或 Trace 若要保留尾部，应按返回值续写或消费上游
  FIFO；需要按整条记录丢弃的日志应先在应用层排队。空闲时写入会在调用者上下文、锁外触发
  `ops->tx_kick()`。`-MR_EAGAIN` 后由底层可写或发送完成事件唤醒
  poll；如采用事件驱动，应使用可保留唤醒的通知，确保事件早于任务休眠时也不会漏掉。

### 线缆帧格式、COBS 成帧与错帧恢复

```text
  Raw Frame (before COBS):
  +----------+----------+------------------------+---------------------+
  | ch (1 B) | flg (1B) | payload (0 .. N bytes) | crc (0 / 2 / 4 B)   |
  +----------+----------+------------------------+---------------------+
        |          |                                        ^
        |          +-- bits[1:0]: 0=NONE, 1=CRC16, 2=CRC32  |
        |              bits[7:2]: reserved (must be 0)      |
        +------------- CRC covers [ch, flg, payload] -------+

  Wire Stream:
  [ COBS(Raw Frame) ][ 0x00 ][ COBS(Next Frame) ][ 0x00 ] ...
```

- **单趟零中间缓冲**：发送直接从 `tx_fifo` 认领分段流式编码进 `tx_buf`
  ；接收通过状态机流式解码直接写入 `rx_buf`，天然支持任意粒度断包（最小 1 字节）与多帧粘包。
- **错帧自动重同步**：连续的 `0x00` 定界符会被自动跳过；COBS 截断、保留标志位非零、长度不足、CRC
  校验失败或超长帧溢出均会准确计入对应统计并在下一个 `0x00` 处自动恢复同步，不污染后续合法帧。
- **`-MR_EAGAIN` 无损续发**：`ops->send()` 返回 `0` / `-MR_EAGAIN`（含部分写）或
  `ops->flush()` 返回 `-MR_EAGAIN` 时，保留当前帧和已发偏移。遇到硬错误则丢弃当前帧并递增
  `tx_err`。如果只提交了帧的一部分就遇到硬错误或主动 `tx_reset`，下次 poll
  先补一个定界符，再发送新帧。已经交给底层的字节无法撤回；补定界符用于恢复帧边界，不是可靠取消或重传。

### 全静态零堆与并发安全

- **零堆运行**：`mr_xmux_init()` 与 `mr_xmux_ch_init()`
  全部使用调用方传入的静态缓冲，模块内部不依赖动态内存分配。
- **短临界区 + 锁外回调**：内部自旋锁仅保护通道链表、FIFO 写入序列化、状态标记、统计与引用计数；COBS
  编解码、`ops->send` / `ops->flush` / `ops->tx_kick` 以及 `rx_entry` /
  `rx_default` 均在锁外执行，支持回调内直接调用 `mr_xmux_ch_write()` 回复或注销自身。

## API 速查

### 复用器与通道生命周期

| API                                                                             | 说明                                                                  |
|---------------------------------------------------------------------------------|-----------------------------------------------------------------------|
| `mr_err_t mr_xmux_init(mr_xmux_t *mux, const mr_xmux_config_t *config)`         | 初始化静态复用器实例（配置线缆缓冲、`mtu`、`ops` 与 CRC 模式）        |
| `mr_err_t mr_xmux_del(mr_xmux_t *mux)`                                          | 删除复用器并自动摘除所有已注册通道                                    |
| `mr_xmux_t *mr_xmux_get(mr_xmux_t *mux)` / `mr_xmux_put(mux)`                   | 增减复用器对象引用计数                                                |
| `mr_err_t mr_xmux_ch_init(mr_xmux_ch_t *ch, const mr_xmux_ch_config_t *config)` | 初始化静态逻辑通道（绑定通道 ID、优先级、静态 TX FIFO 与 `rx_entry`） |
| `mr_err_t mr_xmux_ch_del(mr_xmux_ch_t *ch)`                                     | 删除逻辑通道（若已注册则自动注销）                                    |
| `mr_xmux_ch_t *mr_xmux_ch_get(mr_xmux_ch_t *ch)` / `mr_xmux_ch_put(ch)`         | 增减逻辑通道对象引用计数                                              |
| `mr_err_t mr_xmux_register(mr_xmux_t *mux, mr_xmux_ch_t *ch)`                   | 按优先级升序注册逻辑通道（重复 ID 返回 `-MR_EEXIST`）                 |
| `mr_err_t mr_xmux_unregister(mr_xmux_ch_t *ch)`                                 | 注销逻辑通道                                                          |
| `mr_xmux_ch_t *mr_xmux_find(mr_xmux_t *mux, mr_uint8_t id)`                     | 按通道 ID 查找已注册通道                                              |

### 收发、优先级调度与统计

| API                                                                                        | 说明                                                              |
|--------------------------------------------------------------------------------------------|-------------------------------------------------------------------|
| `mr_ssize_t mr_xmux_ch_write(mr_xmux_ch_t *ch, const void *data, mr_size_t len)`           | 向通道静态 TX FIFO 非阻塞写入字节（ISR 安全），返回实际写入字节数 |
| `mr_size_t mr_xmux_ch_tx_pending(mr_xmux_ch_t *ch)`                                        | 查询单通道 TX FIFO 中待发字节数                                   |
| `mr_err_t mr_xmux_tx_poll(mr_xmux_t *mux)`                                                 | 续发在途帧并按优先级切片调度发送，直至全部清空或返回 `-MR_EAGAIN` |
| `mr_bool_t mr_xmux_tx_pending(mr_xmux_t *mux)`                                             | 查询线缆缓冲或任意通道 FIFO 是否仍有待发数据                      |
| `mr_err_t mr_xmux_tx_reset(mr_xmux_t *mux)`                                                | 清空待发线缆帧与全部通道 TX FIFO                                  |
| `mr_err_t mr_xmux_input(mr_xmux_t *mux, const void *data, mr_size_t len)`                  | 喂入物理流字节分片，流式解码并按通道分发                          |
| `mr_err_t mr_xmux_rx_reset(mr_xmux_t *mux)`                                                | 复位接收 COBS 状态机                                              |
| `mr_err_t mr_xmux_stats_get(mr_xmux_t *mux, mr_xmux_stats_t *stats)`                       | 获取统计快照                                                      |
| `mr_err_t mr_xmux_stats_reset(mr_xmux_t *mux)`                                             | 清零统计计数器                                                    |
| `MR_XMUX_CH_ID(ch)` / `MR_XMUX_CH_PRIO(ch)`                                                | 获取通道 ID 与优先级（数值越小优先级越高）                        |
| `MR_XMUX_CH_OWNER(ch)` / `MR_XMUX_CH_TX_DROP(ch)`                                          | 获取所属复用器指针与通道 TX 丢弃字节计数                          |
| `MR_XMUX_COBS_MAX_SIZE(raw)` / `MR_XMUX_TX_BUF_SIZE(mtu)` / `MR_XMUX_RX_BUF_SIZE(payload)` | 计算 COBS 最大编码长度及静态收发线缆缓冲字节数                    |
