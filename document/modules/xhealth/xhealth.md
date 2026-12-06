# 系统健康监督（XHealth）

轻量级业务层系统健康监督器，通过节点心跳超时检测、业务故障防抖、可选主动巡检与局部自愈回调，对系统健康状态进行分级聚合，并经由解耦的
`ops` 接口实现看门狗门控喂狗与致命故障响应。

| 项目   | 说明                                                                                                      |
|--------|-----------------------------------------------------------------------------------------------------------|
| 功能宏 | `MR_USE_MODULE_XHEALTH`                                                                                   |
| 头文件 | `<mrX/modules/xhealth/mr_xhealth.h>`                                                                      |
| 依赖   | [对象系统](../../kernel/object.md)、[时钟](../../kernel/clock.md)、[基础工具](../../kernel/foundation.md) |
| 测试   | `test/modules/xhealth/xhealth.c`                                                                          |

## 配置

| 配置项                  | 类型 | 默认值 | 说明                          |
|-------------------------|------|--------|-------------------------------|
| `MR_USE_MODULE_XHEALTH` | bool | n      | 启用 XHealth 系统健康监督模块 |

## 快速上手

```c
#include <mrX/modules/xhealth/mr_xhealth.h>
#include <mrX/drivers/wdt/mr_wdt.h>

static mr_xhealth_t sys_health;
static mr_xhealth_node_t comm_node;
static mr_xhealth_node_t sensor_node;

/* 1. 监督器级 ops：解耦硬件看门狗喂狗、致命故障与状态变化通知 */
static void health_wdt_feed(void *priv) {
    mr_wdt_feed((const mr_driver_t *)priv);
}

static void health_on_fatal(void *priv, const mr_xhealth_node_t *culprit) {
    (void)priv;
    /* 记录日志或保存 Coredump 后执行安全停机/复位 */
    (void)culprit;
}

static const mr_xhealth_ops_t sys_health_ops = {
    .get_tick = MR_NULL, /* 为空时默认使用 mr_clock_tick() */
    .wdt_feed = health_wdt_feed,
    .on_fatal = health_on_fatal,
    .on_state_change = MR_NULL,
};

/* 2. 节点级 ops：按需提供局部自愈与主动巡检 */
static mr_err_t comm_recover(mr_xhealth_node_t *node, void *priv) {
    (void)node;
    (void)priv;
    /* 尝试重置通信链路，返回 0 表示恢复成功 */
    return 0;
}

static const mr_xhealth_node_ops_t comm_ops = {
    .check = MR_NULL,
    .recover = comm_recover,
};

void app_health_init(const mr_driver_t *wdt_drv) {
    mr_xhealth_node_config_t comm_config = MR_XHEALTH_NODE_CONFIG_DEFAULT;
    mr_xhealth_node_config_t sensor_config = MR_XHEALTH_NODE_CONFIG_DEFAULT;

    mr_xhealth_init(&sys_health, &sys_health_ops, (void *)wdt_drv);

    /* 关键通信节点：1000ms 心跳超时，最多尝试 2 次局部恢复，耗尽则升级 FATAL */
    comm_config.name = "xrpc";
    comm_config.timeout = MR_TICK_MSEC(1000);
    comm_config.max_recoveries = 2;
    comm_config.flags = MR_XHEALTH_FLAG_CRITICAL;
    comm_config.ops = &comm_ops;
    mr_xhealth_node_init(&comm_node, &comm_config);
    mr_xhealth_register(&sys_health, &comm_node);

    /* 非关键传感器节点：连续失败 3 次进入 ERROR（整机降级但不阻止喂狗） */
    sensor_config.name = "sensor";
    sensor_config.fail_threshold = 3;
    mr_xhealth_node_init(&sensor_node, &sensor_config);
    mr_xhealth_register(&sys_health, &sensor_node);
}

/* 业务侧与主循环/工作队列调用 */
void on_xrpc_frame_ok(void) {
    mr_xhealth_feed(&comm_node);
}

void on_sensor_read(mr_err_t err) {
    mr_xhealth_report(&sensor_node, err);
}

void app_health_poll_loop(void) {
    mr_xhealth_poll(&sys_health);
}
```

## 核心机制与约束

### 健康等级与状态流转

XHealth 定义 4 个递增的严重等级：`MR_XHEALTH_OK`（正常）、`MR_XHEALTH_WARN`
（预警，如未达阈值的偶发失败）、`MR_XHEALTH_ERROR`（持续故障或超时，触发局部恢复）、
`MR_XHEALTH_FATAL`（致命故障）。每次调用 `mr_xhealth_poll()`
时，节点会综合以下三类输入源取最高严重等级，并记录来源位掩码 `fault_flags`：

```text
  +--------------------+
  | Heartbeat Timeout  | --(elapsed >= timeout)--------> ERROR
  +--------------------+
  | Business Report    | --(0 < fail_cnt < threshold)--> WARN
  |                    | --(fail_cnt >= threshold)-----> ERROR
  |                    | --(fatal_latched)-------------> FATAL
  +--------------------+
  | Active check()     | --(returns OK..FATAL)---------> OK..FATAL
  +--------------------+
             |
             v max(hb, report, check)
     [ Candidate State ]
             |
             +--> ERROR & recover() ok ----------------> OK (or remaining faults)
             +--> ERROR & CRITICAL & no recoveries ----> FATAL
             |
             v aggregate all enabled nodes
     [ System State ] ---> (< FATAL)  --> ops->wdt_feed()
                      ---> (== FATAL) --> ops->on_fatal(culprit) (edge-triggered)
```

- **局部恢复与防风暴**：当节点处于 `MR_XHEALTH_ERROR` 且配置了 `ops->recover` 与
  `max_recoveries > 0` 时，`poll()` 会尝试调用 `recover()`。返回 `0` 会重置
  `recover_cnt`、刷新心跳时间并按快照扣减已处理故障计数（保留恢复期间 ISR
  新上报的故障）；返回非 `0` 则递增 `recover_cnt`。若恢复次数耗尽或未配置
  `recover()`，带 `MR_XHEALTH_FLAG_CRITICAL` 标志的节点会升级为
  `MR_XHEALTH_FATAL`，普通节点则保持 `MR_XHEALTH_ERROR`。
- **致命故障锁存**：`mr_xhealth_report_fatal()` 会立即锁存 `fatal_latched`，普通的
  `mr_xhealth_report(node, 0)` 不会清除该锁存（需重新注册节点或重新初始化）。
- **整机聚合与看门狗门控**：所有已启用（`enabled == MR_TRUE`）节点中的最高状态即为系统状态。系统状态
  `< MR_XHEALTH_FATAL` 时调用 `ops->wdt_feed()`；首次跃迁到 `MR_XHEALTH_FATAL`
  时边沿触发 `ops->on_fatal(priv, culprit)` 并停止喂狗。
- **启停语义**：调用 `mr_xhealth_enable(node, MR_FALSE)` 会将节点排除出
  `mr_xhealth_poll()` 的评估与整机聚合（包括已锁存的 `FATAL`），同时保留该节点原有的
  `state`；重新启用时会自动刷新 `last_feed` 时间戳，避免低功耗休眠或启动宽限期后立即误报超时。

### 并发安全与回调约束

- **对象生命周期**：`mr_xhealth_t` 与 `mr_xhealth_node_t` 均继承自 `mr_object_t`
  ，支持静态（`*_init`）与动态（`*_create`）两种创建方式，统一通过 `*_del()` 销毁。
  `poll()`、`foreach()`、`feed()` 与 `enable()`
  在锁外执行外部回调期间均通过引用计数保活，并配合游标指针推进，因此允许在回调或并发线程中安全调用
  `mr_xhealth_unregister()`、`mr_xhealth_node_del()` 或 `mr_xhealth_del()`。
- **ISR 与阻塞约束**：
    - `mr_xhealth_feed()`、`mr_xhealth_report()`、`mr_xhealth_report_fatal()`
      可在中断上下文安全调用，仅更新轻量状态，不在调用路径触发恢复或通知回调。
    - `mr_xhealth_poll()` 必须在任务、主循环或 `mr_work`
      等非中断上下文周期调用；同一监督器实例不允许并发/嵌套 `poll()`
      （重入时直接返回上次系统状态）。
    - `ops->get_tick` 可能在 ISR 中被 `feed()` / `enable()` 调用，必须保持短小且
      ISR 安全；`check` / `recover` / `on_state_change` / `on_fatal` 仅在
      `poll()` 上下文、内部锁外运行，耗时恢复动作建议在 `recover()`
      内通过工作队列异步执行，避免拖慢整轮健康检查。

## API 速查

### 监督器生命周期与轮询

| API                                                                                       | 说明                                                             |
|-------------------------------------------------------------------------------------------|------------------------------------------------------------------|
| `mr_err_t mr_xhealth_init(mr_xhealth_t *health, const mr_xhealth_ops_t *ops, void *priv)` | 初始化静态监督器实例（`ops` 可为 `MR_NULL`）                     |
| `mr_xhealth_t *mr_xhealth_create(const mr_xhealth_ops_t *ops, void *priv)`                | 动态创建监督器实例                                               |
| `mr_err_t mr_xhealth_del(mr_xhealth_t *health)`                                           | 删除监督器并自动摘除所有已注册节点                               |
| `mr_xhealth_t *mr_xhealth_get(mr_xhealth_t *health)`                                      | 获取监督器对象引用                                               |
| `mr_bool_t mr_xhealth_put(mr_xhealth_t *health)`                                          | 释放监督器对象引用                                               |
| `mr_xhealth_state_t mr_xhealth_poll(mr_xhealth_t *health)`                                | 执行一轮健康检查、局部恢复、状态聚合与看门狗服务                 |
| `mr_xhealth_state_t mr_xhealth_get_state(const mr_xhealth_t *health)`                     | 获取最近一次评估的系统健康状态                                   |
| `mr_err_t mr_xhealth_foreach(mr_xhealth_t *health, mr_xhealth_iter_t *iter, void *param)` | 安全遍历已注册节点（不支持同实例嵌套调用，重入返回 `-MR_EBUSY`） |

### 节点管理与状态输入

| API / 宏                                                                                         | 说明                                                              |
|--------------------------------------------------------------------------------------------------|-------------------------------------------------------------------|
| `MR_XHEALTH_NODE_CONFIG_DEFAULT`                                                                 | `mr_xhealth_node_config_t` 默认初始化宏                           |
| `mr_err_t mr_xhealth_node_init(mr_xhealth_node_t *node, const mr_xhealth_node_config_t *config)` | 初始化静态节点                                                    |
| `mr_xhealth_node_t *mr_xhealth_node_create(const mr_xhealth_node_config_t *config)`              | 动态创建节点                                                      |
| `mr_err_t mr_xhealth_node_del(mr_xhealth_node_t *node)`                                          | 删除节点（若已注册会自动注销）                                    |
| `mr_xhealth_node_t *mr_xhealth_node_get(mr_xhealth_node_t *node)`                                | 获取节点对象引用                                                  |
| `mr_bool_t mr_xhealth_node_put(mr_xhealth_node_t *node)`                                         | 释放节点对象引用                                                  |
| `mr_err_t mr_xhealth_register(mr_xhealth_t *health, mr_xhealth_node_t *node)`                    | 将节点注册到监督器并重置其运行态（重复注册返回 `-MR_EEXIST`）     |
| `mr_err_t mr_xhealth_unregister(mr_xhealth_node_t *node)`                                        | 从所属监督器注销节点                                              |
| `mr_err_t mr_xhealth_enable(mr_xhealth_node_t *node, mr_bool_t enable)`                          | 启用或暂停节点监控                                                |
| `mr_err_t mr_xhealth_feed(mr_xhealth_node_t *node)`                                              | 刷新节点心跳时间戳（ISR 安全）                                    |
| `mr_err_t mr_xhealth_report(mr_xhealth_node_t *node, mr_err_t err)`                              | 上报业务结果：`0` 清除可恢复故障，非 `0` 递增失败计数（ISR 安全） |
| `mr_err_t mr_xhealth_report_fatal(mr_xhealth_node_t *node, mr_err_t err)`                        | 立即锁存节点致命故障（ISR 安全）                                  |

### 节点查询与辅助接口

| API / 宏                                                                      | 说明                                                                      |
|-------------------------------------------------------------------------------|---------------------------------------------------------------------------|
| `mr_xhealth_state_t mr_xhealth_node_get_state(const mr_xhealth_node_t *node)` | 获取节点当前健康状态                                                      |
| `mr_err_t mr_xhealth_node_get_err(const mr_xhealth_node_t *node)`             | 获取节点最近一次记录的错误码                                              |
| `const char *mr_xhealth_state_name(mr_xhealth_state_t state)`                 | 获取状态枚举对应的可读字符串（`"OK"` / `"WARN"` / `"ERROR"` / `"FATAL"`） |
| `MR_XHEALTH_NODE_NAME(_node)`                                                 | 获取节点名称                                                              |
| `MR_XHEALTH_NODE_STATE(_node)`                                                | 获取节点状态                                                              |
| `MR_XHEALTH_NODE_ERR(_node)`                                                  | 获取节点最近错误码                                                        |
| `MR_XHEALTH_NODE_FAULTS(_node)`                                               | 获取节点故障来源位掩码（`MR_XHEALTH_FAULT_*`）                            |
| `MR_XHEALTH_NODE_FAIL_CNT(_node)`                                             | 获取节点连续失败次数                                                      |
| `MR_XHEALTH_NODE_RECOVER_CNT(_node)`                                          | 获取节点当前恢复尝试次数                                                  |
