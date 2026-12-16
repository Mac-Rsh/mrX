# CAN 驱动（CAN）

CAN 驱动在设备驱动框架之上提供 Classic CAN 2.0A/B 与 CAN-FD（Flexible Data-Rate）控制器抽象，支持波特率与显式位时序配置、CAN-FD 发送延迟补偿（TDC）、硬件接收过滤、非阻塞批量帧收发、按标记取消与异步发送结果通知、总线状态监控及 Bus-Off 恢复。

| 项目   | 说明                                                                |
|--------|---------------------------------------------------------------------|
| 功能宏 | `MR_USE_DRIVER_CAN`（CAN-FD 支持需额外启用 `MR_USE_DRIVER_CAN_FD`） |
| 头文件 | `<mrX/drivers/can/mr_can.h>`                                        |
| 依赖   | [驱动框架](../driver.md)、[等待队列](../../kernel/wait.md)          |
| 测试   | `test/drivers/can/can.c`                                            |

## 配置

| 配置项                  | 类型 | 默认值 | 说明                                                             |
|-------------------------|------|--------|------------------------------------------------------------------|
| `MR_USE_DRIVER_CAN`     | bool | n      | 启用 CAN 驱动（依赖 `MR_USE_DRIVER`）                            |
| `MR_USE_DRIVER_CAN_FD`  | bool | n      | 启用 CAN-FD 协议支持，数据负载扩展至 64 字节并启用数据相位与 TDC（依赖 `MR_USE_DRIVER_CAN`） |

## 快速上手

以下示例配置控制器并提交一帧，不需要接收过滤器。示例函数返回 `0` 表示 `mr_can_send()` 返回 `1`（后端已接受该帧），实际发送结果由 TX 事件通知。示例归还查找取得的引用，控制器保持启用。

```c
#include <mrX/drivers/can/mr_can.h>

mr_err_t can_example(const char *name) {
    mr_driver_t *can;
    mr_can_config_t cfg = {
        .bitrate = 500000U,
        .sample_point = 875U,
        .auto_recover = 1U,
        .mode = MR_CAN_MODE_NORMAL,
    };
    mr_can_frame_t frame = {
        .id = 0x123U,
        .marker = 1U,
        .len = 4U,
        .data = {0x11U, 0x22U, 0x33U, 0x44U},
    };
    mr_ssize_t count;
    mr_err_t ret;

    /* Find CAN driver */
    can = mr_driver_find(name);
    if (can == MR_NULL) {
        return -MR_ENODEV;
    }

    /* Configure CAN controller */
    ret = mr_driver_setup(can);
    if (ret != 0) {
        goto _exit;
    }
    ret = mr_can_configure(can, &cfg);
    if (ret != 0) {
        goto _exit;
    }

    /* Send CAN frame */
    count = mr_can_send(can, &frame);
    if (count != 1) {
        ret = (count < 0) ? (mr_err_t)count : -MR_EAGAIN;
    }

_exit:
    /* Put driver reference */
    mr_can_put(can);
    return ret;
}
```

## 核心机制与约束

- **控制器配置、位时序与 TDC**：
  - `mr_can_configure` 中 `bitrate` 单位为 `bit/s`，`sample_point` 单位为千分比（`1..999`，`0` 表示由后端选择默认采样点）。`bitrate == 0` 表示关闭控制器并忽略其余字段；非零 `bitrate` 启用控制器，并覆盖此前通过 `mr_can_timing_configure` 设置的显式位时序与 TDC 参数。
  - 启用 `MR_USE_DRIVER_CAN_FD` 时，若 `fd == 0` 则 `data_bitrate` 与 `data_sample_point` 必须为 `0`；若 `fd == 1` 且 `data_bitrate == 0` 则禁用 BRS（且 `data_sample_point` 必须为 `0`），否则要求 `data_bitrate >= bitrate`。
  - 需精确控制寄存器分频、时间份额（TQ）或 CAN-FD 发送延迟补偿（TDC）时，可在控制器启用后调用 `mr_can_timing_configure` 分别配置 `MR_CAN_PHASE_NOMINAL` 与 `MR_CAN_PHASE_DATA`（要求 `prescaler`、`seg1`、`seg2`、`sjw` 均大于 `0`，且 `sjw <= seg1`、`sjw <= seg2`）。
  - CAN-FD 数据相位的 TDC 字段（`tdc_mode`、`tdc_offset`、`tdc_filter`）包含在 `mr_can_timing_config_t` 中，`tdc_offset` 与 `tdc_filter` 单位均为控制器内核时钟周期（minimum time quanta）：`MR_CAN_TDC_OFF` 关闭 TDC（忽略 `tdc_offset`/`tdc_filter`）；`MR_CAN_TDC_AUTO` 由硬件自动测量环路延迟并叠加 `tdc_offset`（`0` 表示后端默认）；`MR_CAN_TDC_MANUAL` 直接使用 `tdc_offset` 而不启用硬件测量。标称相位忽略 TDC 字段；若仅微调 TDC，可先调用 `mr_can_timing_configuration(MR_CAN_PHASE_DATA, ...)` 读出当前参数修改后再回写。
- **接收过滤默认策略**：
  - 接收前调用 `mr_can_filter_add` 并保存返回的过滤器 ID。不再需要该规则时，用 `mr_can_filter_remove` 按 ID 移除，避免重复添加占用硬件槽位。
  - **在未添加任何有效过滤器（包括刚启用控制器或调用 `mr_can_filter_clear` 之后）时，控制器默认拒绝所有接收帧**。
  - `MR_CAN_FILTER_IDE` 严格区分 11 位标准帧与 29 位扩展帧（无 `IDE` 掩码）。若需要全通接收，必须显式添加 `mask == 0` 的标准帧和/或扩展帧过滤器。
  - 远程帧匹配由 `MR_CAN_FILTER_RTR` 与 `MR_CAN_FILTER_RTR_MASK` 控制：`RTR_MASK == 0` 表示忽略 RTR 位（同时允许数据帧与远程帧，此时 `RTR` 必须为 `0`）；`RTR_MASK == 1` 时精确匹配 `RTR` 位。
- **非阻塞批量收发与保序约定**：
  - `mr_can_read` / `mr_can_write` 均为非阻塞批量接口，另有单帧便捷封装 `mr_can_recv` / `mr_can_send`。`mr_can_write` 会先对整个 `frames[0..count-1]` 做合法性预检（ID 范围、标志组合、DLC 长度），任一帧非法时直接返回错误且不提交前缀帧。
  - `mr_can_write` 返回被后端接收的前缀帧数（队列满返回 `-MR_EAGAIN`，控制器未启用返回 `-MR_ENODEV`）；返回成功仅表示帧已进入发送队列/邮箱，调用返回后输入数组即可复用。
  - **发送保序约定**：对于提交到队列的同 ID 帧（例如 ISO-TP 多帧序列），后端必须严格保持提交顺序发送，不得因硬件邮箱仲裁策略导致同 ID 帧乱序。
- **`marker`、TX 回调与故障标记**：
  - `mr_can_frame_t.marker` 仅为用户自定义的 16 位标签（`0..65535` 均有效），**无论 `marker` 取何值（包括 `0`），只要开启对应 TX 事件，每个已接受的发送帧最终都必须触发且仅触发一次 `MR_CAN_WAIT_TX_DONE` 或 `MR_CAN_WAIT_TX_ERROR` 回调**，并在借用的 `const mr_can_event_data_t *` 中原样回传 `marker` 与控制器本地微秒时间戳 `timestamp`。
  - 总线自动重传不属于终态错误。终态失败触发 `MR_CAN_WAIT_TX_ERROR` 时，`data->flags` 携带对应故障位掩码：`MR_CAN_TX_ABORTED`（软件取消或停机中止）、`MR_CAN_TX_ARB_LOST`（如 `one_shot` 模式下仲裁丢失）、`MR_CAN_TX_BUS_ERROR`（终态总线/协议错误）、`MR_CAN_TX_BUS_OFF`（进入 Bus-Off 导致失败）；`MR_CAN_WAIT_TX_DONE` 时 `data->flags` 恒为 `MR_CAN_TX_NONE`（`0`）。
  - 后端 `read` 填充接收帧时应将 `marker` 清零，避免复用缓冲区时残留脏标记。
  - 订阅 `MR_CAN_WAIT_TX_DONE` / `MR_CAN_WAIT_TX_ERROR` 的 `mr_waiter_t` **不应设置 `MR_WAIT_EDGE`**，以免连续同类型发送完成事件被边沿去重合并。
- **发送取消与总线恢复**：
  - `mr_can_tx_abort` 中止全部待发帧；`mr_can_tx_cancel(drv, marker)` 按 `marker` 取消匹配的待发帧（无匹配帧返回 `-MR_ENOENT`；需精准取消单帧时，调用方应为在途帧分配不重复的 `marker`）。被取消的帧在开启 `MR_CAN_WAIT_TX_ERROR` 时统一以 `MR_CAN_TX_ABORTED` 上报。
  - `mr_can_state` 查询总线状态（`bus_state`：`STOPPED`/`ACTIVE`/`WARNING`/`PASSIVE`/`BUS_OFF`）、TEC/REC 错误计数与最近协议错误位掩码（`MR_CAN_ERR_*`）；处于 `BUS_OFF` 且未开启 `auto_recover` 时，可调用 `mr_can_recover` 触发恢复并通过 `MR_CAN_WAIT_STATE_CHANGE` 或轮询 `mr_can_state` 确认完成。
- **停机与并发安全**：
  - `mr_driver_shutdown` 依次通过 `configure(bitrate = 0)` 关闭控制器、调用 `filter_clear` 清除过滤器、再销毁内部 `mr_waitable_t`。控制器停机前应先将所有在途帧以 `MR_CAN_TX_ABORTED` 结清；非销毁路径下若关停或清过滤器失败，保持 `SETUP` 状态以便重试 `shutdown`。
  - 若最后一个引用释放时仍有在途帧，驱动可在销毁 `waitable` 前同步上报终态事件。调用方须保持等待者及回调上下文有效至通知结束。析构期间，回调可回收帧关联的资源，但不得重新提交帧或调用正在销毁的驱动接口。
  - 公共层不维护内部锁与软件 FIFO，配置、过滤管理与启停应由调用方串行化；`mr_can_event_raise` 在事件发起者上下文（通常为 ISR）同步执行回调，回调不可阻塞且 `data` 指针仅在当次回调期间有效。

## API 速查

### 生命周期与管理

| API                                            | 说明                                 |
|------------------------------------------------|--------------------------------------|
| `MR_CAN_DEFINE` / `MR_CAN_INSTALL`             | 编译期静态定义 / 安装 CAN 驱动       |
| `MR_HT_CAN_INSTALL`                            | 通过 HardTree 安装 CAN 驱动实例      |
| `mr_can_init` / `mr_can_create` / `mr_can_del` | 初始化静态实例 / 动态创建 / 删除驱动 |
| `mr_can_get` / `mr_can_put`                    | 驱动引用计数加一 / 减一              |

### 配置、位时序与工具

| API                                                       | 说明                                                                 |
|-----------------------------------------------------------|----------------------------------------------------------------------|
| `mr_can_configure` / `mr_can_configuration`               | 配置 / 回读控制器生效参数（波特率、采样点、模式、FD、重传与恢复）    |
| `mr_can_timing_configure` / `mr_can_timing_configuration` | 配置 / 回读指定相位（`NOMINAL` / `DATA`）显式位时序及 CAN-FD TDC     |
| `mr_can_dlc_to_len` / `mr_can_len_to_dlc`                 | Classic CAN / CAN-FD 的 DLC 与字节长度互转（非法返回 `0xff`）        |

### 收发、取消与诊断

| API                                                    | 说明                                                               |
|--------------------------------------------------------|--------------------------------------------------------------------|
| `mr_can_read` / `mr_can_recv`                          | 非阻塞批量 / 单帧读取接收帧                                        |
| `mr_can_write` / `mr_can_send`                         | 非阻塞批量 / 单帧提交发送帧                                        |
| `mr_can_tx_abort`                                      | 中止全部待发帧                                                     |
| `mr_can_tx_cancel`                                     | 按 `marker` 取消匹配的待发帧                                       |
| `mr_can_filter_add` / `filter_remove` / `filter_clear` | 添加 / 删除 / 清空硬件接收过滤器                                   |
| `mr_can_state` / `mr_can_recover`                      | 查询总线状态与错误计数器 / 触发 Bus-Off 恢复                       |
| `mr_can_event_enable` / `event_disable`                | 开关后端硬件事件源                                                 |
| `mr_can_event_attach`                                  | 挂接 `mr_waiter_t` 订阅 `MR_CAN_WAIT_*` 事件                       |
| `mr_can_event_raise`                                   | 同步派发事件与 `mr_can_event_data_t`（供后端调用）                 |

## 内部实现

`drivers/can/can.c` 实现配置参数范围校验（采样点、FD 数据段波特率关系、TDC 模式、显式位时序约束）、发送帧全批预检、过滤器标志与 ID 掩码校验，以及 `mr_can_data_t.event` 的初始化与可重试 `deinit` 停机流程；公共层不缓存配置或帧队列，控制器状态与有效参数均由后端直接维护。
