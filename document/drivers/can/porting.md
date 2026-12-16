# CAN 驱动移植指南

本文面向平台与外设驱动开发者，说明如何实现 `mr_can_ops_t` 并接入 CAN 驱动框架。公共 API 与使用方式见 [CAN 驱动](can.md)。

## 移植边界

| 职责                                                                    | 归属       |
|-------------------------------------------------------------------------|------------|
| 类型校验、`mr_can_data_t.event` 的初始化与销毁                          | CAN 公共层 |
| `sample_point` 范围、CAN-FD 数据段配置关系、TDC 模式与位时序基础校验    | CAN 公共层 |
| `write` 发送帧全批预检（标志组合、标准/扩展 ID 范围、DLC 有效长度）     | CAN 公共层 |
| 过滤器标志与 ID 范围校验                                                | CAN 公共层 |
| 可选回调缺失时的 `-MR_ENOSYS` 返回与 `deinit` 停机/清过滤器编排         | CAN 公共层 |
| 波特率量化、显式位时序/TDC 寄存器映射、有效参数回读与硬件状态维护       | Backend    |
| 硬件接收过滤表管理、默认拒收策略与 RX/TX 邮箱/FIFO 队列调度             | Backend    |
| 在途帧 `marker` 保留、单帧取消/全清、时间戳采集、故障标记与事件中断派发 | Backend    |

## 操作表（ops）

### 必需回调

公共层入口对下列成员使用 `MR_ASSERT` 检查，不可为 `MR_NULL`：

| 成员            | 原型要点                                                                  | 约定                                                                                                   |
|-----------------|---------------------------------------------------------------------------|--------------------------------------------------------------------------------------------------------|
| `configure`     | `(drv, const mr_can_config_t *config) -> mr_err_t`                        | `bitrate == 0` 停用硬件并结清在途帧；非零 `bitrate` 配置模式/波特率并替换显式 timing/TDC；失败不留残态 |
| `configuration` | `(drv, mr_can_config_t *config) -> mr_err_t`                              | 返回实际生效配置（含显式 `timing_configure` 引起的波特率/采样点变化）；停用时 `bitrate` 返回 `0`       |
| `read`          | `(drv, mr_can_frame_t *frames, mr_size_t count) -> mr_ssize_t`            | 非阻塞读取最多 `count` 帧，填充 `id`/`timestamp`/`flags`/`len`/`data` 并将 `marker` 清零；空返回 `0`，停用返回 `-MR_ENODEV` |
| `write`         | `(drv, const mr_can_frame_t *frames, mr_size_t count) -> mr_ssize_t`      | 非阻塞接受前缀帧数；拒绝当前模式未启用的 FD/BRS 帧；满返回 `-MR_EAGAIN`，停用返回 `-MR_ENODEV`         |

### 可选回调

未实现的可选成员置 `MR_NULL`，公共层将返回 `-MR_ENOSYS`：

| 成员                   | 原型要点                                                                           | 约定                                                                                        |
|------------------------|------------------------------------------------------------------------------------|---------------------------------------------------------------------------------------------|
| `timing_configure`     | `(drv, mr_can_phase_t phase, const mr_can_timing_config_t *config) -> mr_err_t`    | 配置启用相位的显式位时序（含数据相位 TDC），保持工作模式并更新生效配置；停用返回 `-MR_ENODEV` |
| `timing_configuration` | `(drv, mr_can_phase_t phase, mr_can_timing_config_t *config) -> mr_err_t`          | 回读当前生效位时序（含数据相位 TDC）；未启用的数据相位返回 `-MR_ENOSYS`                     |
| `state`                | `(drv, mr_can_state_t *state) -> mr_err_t`                                         | 返回总线状态（`bus_state`）、TEC/REC 及最近/锁存协议错误掩码 `MR_CAN_ERR_*`                 |
| `recover`              | `(drv) -> mr_err_t`                                                             | 触发或确认进行中的 Bus-Off 恢复；停用返回 `-MR_ENODEV`                                  |
| `tx_abort`             | `(drv) -> mr_err_t`                                                             | 中止全部待发帧并上报 `MR_CAN_TX_ABORTED`；停用返回 `-MR_ENODEV`                         |
| `tx_cancel`            | `(drv, mr_uint16_t marker) -> mr_err_t`                                         | 取消匹配 `marker` 的待发帧并上报 `MR_CAN_TX_ABORTED`；无匹配返回 `-MR_ENOENT`           |
| `filter_add`           | `(drv, const mr_can_filter_t *filter) -> mr_ssize_t`                            | 分配并返回非负 `mr_uint16_t` 过滤器 ID；规则不支持返回 `-MR_ENOSYS`，表满返回 `-MR_ENOMEM` |
| `filter_remove`        | `(drv, mr_uint16_t filter_id) -> mr_err_t`                                      | 按 ID 移除过滤器；无效 ID 返回 `-MR_ENOENT` 或 `-MR_EINVAL`                             |
| `filter_clear`         | `(drv) -> mr_err_t`                                                             | 清空所有硬件过滤器并恢复默认拒收状态                                                    |
| `event_control`        | `(drv, mr_uint32_t events, mr_bool_t enable) -> mr_err_t`                       | 按位掩码开关硬件事件中断源                                                              |

## 关键契约

- **默认拒收策略**：控制器启用后在未添加任何过滤器时，以及调用 `filter_clear` 之后，必须拒绝所有接收帧（例如在 STM32 FDCAN 上将全局非匹配帧策略设为 Reject；在 bxCAN 上保持无激活滤波器）。
- **发送保序**：对于同 ID 的排队帧，backend 必须按提交顺序发送（例如 bxCAN 开启 TXFP 按请求顺序发送，或 FDCAN 使用 TX FIFO 模式），避免多帧协议乱序。
- **全帧 TX 回调与故障标记**：
  - 不得以 `marker == 0` 跳过回调；每个被 `write` 接受的帧，无论 `marker` 取何值，在对应事件开启时都必须精确上报一次 `MR_CAN_WAIT_TX_DONE`（`flags = MR_CAN_TX_NONE`）或 `MR_CAN_WAIT_TX_ERROR`（携带 `MR_CAN_TX_ABORTED` / `ARB_LOST` / `BUS_ERROR` / `BUS_OFF`）。
  - 每次 `mr_can_event_raise` 仅能上报单个 `TX_DONE` 或 `TX_ERROR` 结果，不可与其他事件位合并。
  - 必须先清除硬件挂起标志再调用 `mr_can_event_raise`；控制器停机或销毁完成后禁止继续派发事件。
- **配置原子性与 TDC 覆盖**：`configure` 失败时不得破坏原有硬件状态。非零 `bitrate` 的 `configure` 应重置/重算显式位时序与 TDC（例如高速数据相位下按默认策略开启或关闭 TDC）；若硬件不支持 `MR_CAN_TDC_MANUAL`，`timing_configure(MR_CAN_PHASE_DATA, ...)` 应返回 `-MR_ENOSYS`。标称相位忽略 TDC 字段。
- **停机与销毁路径**：`can_deinit` 先调用 `configure(bitrate = 0)`，再调用 `filter_clear`，最后销毁 `waitable`。
  - 后端必须同步停机与发送完成中断，确保同一帧只由一条路径结清。已完成的帧按实际结果上报；对停机中止的帧，若已开启 `MR_CAN_WAIT_TX_ERROR`，须在 `waitable` 销毁前逐帧上报 `MR_CAN_TX_ABORTED`，并原样回传 `marker`。
  - 不得因 `MR_DRIVER_IS_DYING(drv)` 为真而跳过终态通知。此时即使发生硬件错误，也必须强制停止硬件与中断输出，并确保停机返回后没有仍在执行或待派发的事件回调。

## HardTree 安装

使用 `<mrX/drivers/can/mr_can.h>` 提供的 `MR_HT_CAN_INSTALL(_id, _priv, _ops)` 宏安装实例。公共层 `mr_can_data_t` 无需额外标准属性，外设寄存器基址、时钟、中断号与引脚复用等平台私有属性由平台自行定义并填充 `_priv`。

## 验收要点

- [ ] 启用控制器且未添加过滤器（或 `filter_clear` 后）严格拒绝全部接收帧；添加标准/扩展/RTR 过滤器后准确匹配。
- [ ] `configure` 量化波特率与采样点，`configuration` 返回实际生效值；显式 `timing_configure`（含 CAN-FD 数据相位 TDC）生效且被后续 `configure` 正确覆盖。
- [ ] 同 ID 连续提交帧按提交顺序发出；`marker == 0` 与非零 `marker` 均按实际结果精确上报 `TX_DONE` 或带故障标记的 `TX_ERROR`。
- [ ] `tx_cancel` 精确取消匹配待发帧并上报 `MR_CAN_TX_ABORTED`，无匹配返回 `-MR_ENOENT`；`tx_abort` 结清全部待发帧。
- [ ] `BUS_OFF` 状态上报、手动 `recover` 及 `shutdown` 停机（含失败重试与 `DYING` 强制停机）均无中断残留或死锁。
