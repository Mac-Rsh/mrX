# 分层状态机（XFSM）

确定性、零堆分配的分层有限状态机（HSM）模块，采用 **声明式状态规则表优先 + 普通 C
动作函数**的组织方式，基于 `mr_object_t` 管理实例生命周期，支持父子状态继承、动/静态初始子状态（
`INIT`）、按最近公共祖先（LCA）路径自动触发 `EXIT`/`ENTRY`
、事件守卫（Guard）与内部转换、可选静态事件队列以及按事件类型精确重放/丢弃的延迟队列（Defer/Recall/Drop），并可自动接入
`MR_USE_TRACE` 记录状态迁移轨迹。

| 项目   | 说明                                                                                                              |
|--------|-------------------------------------------------------------------------------------------------------------------|
| 功能宏 | `MR_USE_MODULE_XFSM`                                                                                              |
| 头文件 | `<mrX/modules/xfsm/mr_xfsm.h>`                                                                                    |
| 依赖   | [对象系统](../../kernel/object.md)、[基础工具](../../kernel/foundation.md)、[跟踪](../../kernel/trace.md)（可选） |
| 测试   | `test/modules/xfsm/xfsm.c`                                                                                        |

## 配置

| 配置项                     | 类型 | 默认值 | 说明                                                                 |
|----------------------------|------|--------|----------------------------------------------------------------------|
| `MR_USE_MODULE_XFSM`       | bool | n      | 启用 XFSM 分层状态机模块                                             |
| `MR_CFG_XFSM_MAX_DEPTH`    | int  | 8      | 最大状态嵌套深度（范围 2~32），用于限定栈上 LCA 路径与 `INIT` 链深度 |
| `MR_USE_MODULE_XFSM_TRACE` | bool | y      | 当 `MR_USE_TRACE` 启用时自动打点状态机生命周期与状态迁移轨迹         |

## 快速上手

状态 ID 约定 `0` 保留为 `MR_XFSM_STATE_NONE`，业务状态枚举从 `1` 开始，因此未填写的
`.parent` / `.initial` 天然为“无”，且无需任何状态前置声明；信号 ID 约定 `0` 保留为
`MR_XFSM_SIG_ANY`，业务信号从 `MR_XFSM_SIG_USER`（`1`）开始。

```c
#include <mrX/modules/xfsm/mr_xfsm.h>

enum link_state {
    OFFLINE = 1,
    ONLINE,
    AUTH,
    READY,
    LINK_STATE_MAX,
};

enum link_sig {
    LINK_UP = MR_XFSM_SIG_USER,
    LINK_DOWN,
    AUTH_OK,
    AUTH_FAIL,
    SEND_REQ,
};

typedef struct link_ctx {
    mr_xfsm_t fsm;
    mr_xfsm_event_t ev_buf[8];
    mr_xfsm_event_t defer_buf[4];
} link_ctx_t;

/* 1. 业务动作函数：照常写普通 C 函数 */
static void begin_auth(mr_xfsm_t *fsm) {
    link_ctx_t *link = (link_ctx_t *)MR_XFSM_PRIV(fsm);
    (void)link;
    /* 发起鉴权请求 */
}

static void on_link_ready(mr_xfsm_t *fsm) {
    /* 进入 READY 表示发送条件已满足，只精确重放 SEND_REQ */
    (void)mr_xfsm_recall(fsm, SEND_REQ);
}

static void on_online_exit(mr_xfsm_t *fsm) {
    /* 断连退出 ONLINE 时显式丢弃失效的待发请求 */
    (void)mr_xfsm_drop_defer(fsm, SEND_REQ);
}

static void send_packet(mr_xfsm_t *fsm, const mr_xfsm_event_t *ev) {
    (void)fsm;
    (void)ev;
    /* 调用驱动发送数据包 */
}

/* 2. 声明式状态规则表（const，常驻 Flash/ROM，打开文件即见业务主线） */
static const mr_xfsm_state_t link_states[LINK_STATE_MAX] = {
    [OFFLINE] = {
        .name = "offline",
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(LINK_UP, MR_XFSM_GOTO(ONLINE))
        ),
    },
    [ONLINE] = {
        .name = "online",
        .initial = AUTH,
        .exit = on_online_exit,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(LINK_DOWN, MR_XFSM_GOTO(OFFLINE))
        ),
    },
    [AUTH] = {
        .name = "auth",
        .parent = ONLINE,
        .enter = begin_auth,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(AUTH_OK,   MR_XFSM_GOTO(READY)),
            MR_XFSM_ON(AUTH_FAIL, MR_XFSM_GOTO(OFFLINE)),
            MR_XFSM_ON(SEND_REQ,  MR_XFSM_DEFER_RULE)
        ),
    },
    [READY] = {
        .name = "ready",
        .parent = ONLINE,
        .enter = on_link_ready,
        .rules = MR_XFSM_RULES(
            MR_XFSM_ON(SEND_REQ, MR_XFSM_DO(send_packet))
        ),
    },
};

/* 3. 初始化与启动（零堆分配） */
void link_fsm_init(link_ctx_t *link) {
    mr_xfsm_config_t cfg = MR_XFSM_CONFIG_DEFAULT;

    cfg.name = "link";
    cfg.states = link_states;
    cfg.state_count = MR_ARRAY_SIZE(link_states);
    cfg.initial = OFFLINE;
    cfg.event_buf = link->ev_buf;
    cfg.event_cap = MR_ARRAY_SIZE(link->ev_buf);
    cfg.defer_buf = link->defer_buf;
    cfg.defer_cap = MR_ARRAY_SIZE(link->defer_buf);
    cfg.priv = link;

    mr_xfsm_init(&link->fsm, &cfg);
    mr_xfsm_start(&link->fsm);
}

/* 4. 驱动回调只报事实，不查状态、不决定迁移 */
mr_err_t on_driver_link_down(link_ctx_t *link) {
    return mr_xfsm_post(&link->fsm, LINK_DOWN, 0U);
}
```

## 核心机制与约束

### 声明式规则表与动态逃生舱

每个事件在当前叶状态及其祖先链上按以下顺序匹配：

1. **顺序扫描 `.rules`**：匹配信号（或 `MR_XFSM_SIG_ANY`）且 `.guard` 为空或返回
   `MR_TRUE` 的第一条规则：
    - `MR_XFSM_ON(sig, MR_XFSM_GOTO(target))`：外部跳转或自跳转。
    - `MR_XFSM_ON(sig, MR_XFSM_DO_GOTO(action, target))`：先按 LCA 退出旧状态链，再执行转移动作
      `action`，最后进入目标状态链与 `INIT`。
    - `MR_XFSM_ON(sig, MR_XFSM_DO(action))`：内部转换，仅执行 `action`，不触发任何
      `EXIT`/`ENTRY`。
    - `MR_XFSM_ON(sig, MR_XFSM_SWALLOW)`：吞掉事件（拦截父状态处理），不触发任何
      `EXIT`/`ENTRY`。
    - `MR_XFSM_ON(sig, MR_XFSM_DEFER_RULE)`：将事件压入延迟队列。
    - `MR_XFSM_ON_IF(sig, guard, act)`：附带 Guard
      守卫条件；守卫失败时继续检查后续规则，全部未命中则向父状态冒泡。
2. **可选 `.fallback` 逃生舱**：若当前状态规则表未命中且配置了 `.fallback`
   ，调用该函数（内部可用 `mr_xfsm_tran(fsm, target)` 动态选择跳转目标）；返回
   `MR_XFSM_IGNORED` 时继续向 `.parent` 冒泡。

### LCA 路径与 INIT 链

```text
  Current Leaf (S11) --[sig, param]--> scan rules/fallback, bubble up to source
                                                 |
       +-----------------------------------------+-----------------------------------------+
       |                                         |                                         |
       v INTERNAL / SWALLOW                      v DEFER                                   v GOTO(target)
  Run optional action                      Push to defer_q                       Compute LCA(source, target)
  (no EXIT / no ENTRY)                                                                     |
                                                                                           v
                                                                                  EXIT: leaf -> ... -> LCA child
                                                                                           |
                                                                                           v
                                                                                  Run optional transition action
                                                                                           |
                                                                                           v
                                                                                  ENTRY: LCA child -> ... -> target
                                                                                           |
                                                                                           v
                                                                                  INIT: .init() or .initial -> leaf
```

- **普通跳转（`source != target`）**：计算 `source` 与 `target` 的最近公共祖先
  `lca`，自底向上退出至 `lca` 子节点，再自顶向下进入至 `target`。
- **自跳转（`source == target`）**：`lca` 取 `states[source].parent`，完整退出当前叶状态直至
  `source` 本身，再重新进入 `source` 并执行 `INIT`。
- **子跳父 / 父跳子**：公共祖先保持激活不退出；子跳父后会继续触发目标父状态的
  `INIT` 链。
- **动态与静态 `INIT`**：优先调用 `.init(fsm)`，若返回 `MR_XFSM_STATE_NONE` 则回退到静态
  `.initial`。

### 零堆分配、非重入安全与精确延迟队列

- **运行期严格零堆分配**：仅使用静态 `mr_object_t` 类型，无任何 `mr_malloc`/
  `mr_free` 调用；LCA 与 `INIT` 路径栈深度受 `MR_CFG_XFSM_MAX_DEPTH`
  限定；事件队列与延迟队列由调用方提供静态数组。
- **非重入安全与裸机/RTOS 通用**：每个实例内置 `mr_spinlock_t`（`irqsave` 保护队列与
  `busy` 标志，所有用户回调均在锁外执行）。在 `start`/`stop`/`dispatch`/`process`/
  `process_one` 执行期间，重入调用上述 RTC 接口会立即返回 `-MR_EBUSY`；`post`/
  `post_front`/`defer`/`recall`/`recall_one`/`drop_defer` 均可在中断、多任务或状态回调内部安全调用。
- **按事件类型精确 Recall / Drop**：`mr_xfsm_recall(fsm, sig)` 与
  `mr_xfsm_drop_defer(fsm, sig)` 在环形延迟队列中原地过滤（O (1)
  栈空间、零堆分配），仅提取或丢弃匹配 `sig` 的事件，严格保持其余延迟事件与被重放事件的
  FIFO 顺序；传入 `MR_XFSM_SIG_ANY` 表示匹配全部延迟事件。

### Trace 自动打点

当开启 `MR_USE_TRACE` 与 `MR_USE_MODULE_XFSM_TRACE` 时，XFSM 使用标签 `"xfsm"`
自动输出以下内核跟踪事件：

| 事件名       | 类型        | 参数                                | 说明                         |
|--------------|-------------|-------------------------------------|------------------------------|
| `start`      | EVENT       | `(fsm, state_id)`                   | 状态机启动完成后的初始叶状态 |
| `stop`       | EVENT       | `(fsm, prev_state_id)`              | 状态机停止前的叶状态         |
| `dispatch`   | BEGIN / END | `(fsm, state_id, sig/status)`       | 单次事件 RTC 派发区间        |
| `tran`       | EVENT       | `(fsm, from_id, target_id, lca_id)` | 状态迁移路径摘要             |
| `exit`       | EVENT       | `(fsm, state_id)`                   | 触发状态 `exit` 回调         |
| `entry`      | EVENT       | `(fsm, state_id)`                   | 触发状态 `enter` 回调        |
| `defer`      | EVENT       | `(fsm, state_id, sig)`              | 事件进入延迟队列             |
| `recall`     | EVENT       | `(fsm, sig, count)`                 | 延迟事件重放至事件队列       |
| `drop_defer` | EVENT       | `(fsm, sig, count)`                 | 延迟事件被显式丢弃           |

## API 参考

### 生命周期与引用计数

| 接口                                    | 说明                                                     |
|-----------------------------------------|----------------------------------------------------------|
| `mr_xfsm_init(fsm, config)`             | 初始化状态机实例并绑定状态表与静态队列缓冲区（零堆分配） |
| `mr_xfsm_create(config)`                | 在堆上动态分配状态机实例（未提供队列缓冲时一并分配）     |
| `mr_xfsm_del(fsm)`                      | 删除实例（若已启动且未处于 RTC 中，先自动退出活动状态）  |
| `mr_xfsm_get(fsm)` / `mr_xfsm_put(fsm)` | 增减 `mr_object_t` 引用计数                              |
| `mr_xfsm_start(fsm)`                    | 进入初始状态树并执行 `INIT` 链                           |
| `mr_xfsm_stop(fsm)`                     | 自叶至根退出所有活动状态并清空队列                       |

### 事件派发、队列与延迟管理

| 接口                                  | 说明                                                                         |
|---------------------------------------|------------------------------------------------------------------------------|
| `mr_xfsm_dispatch(fsm, sig, param)`   | 同步派发单个事件（严格非重入，重入返回 `-MR_EBUSY`）                         |
| `mr_xfsm_post(fsm, sig, param)`       | 线程/中断/回调安全地向事件队列尾部投递事件                                   |
| `mr_xfsm_post_front(fsm, sig, param)` | 向事件队列头部投递高优先级事件                                               |
| `mr_xfsm_process_one(fsm)`            | 从事件队列取出并派发 1 个事件（返回 1/0 或负错误码）                         |
| `mr_xfsm_process(fsm)`                | 排空事件队列并按 RTC 顺序派发全部待处理事件                                  |
| `mr_xfsm_defer(fsm, sig, param)`      | 显式将事件压入延迟队列                                                       |
| `mr_xfsm_recall(fsm, sig)`            | 按 FIFO 顺序将匹配 `sig`（或 `MR_XFSM_SIG_ANY`）的延迟事件重放到事件队列头部 |
| `mr_xfsm_recall_one(fsm, sig)`        | 重放最早 1 条匹配 `sig` 的延迟事件到事件队列头部                             |
| `mr_xfsm_drop_defer(fsm, sig)`        | 丢弃匹配 `sig`（或 `MR_XFSM_SIG_ANY`）的延迟事件，保留其余事件顺序           |
| `mr_xfsm_flush_queue(fsm)`            | 清空事件队列，返回丢弃条数                                                   |

### 状态查询与动态逃生舱

| 接口                                                    | 说明                                                     |
|---------------------------------------------------------|----------------------------------------------------------|
| `mr_xfsm_tran(fsm, target)`                             | 在 `.fallback` 回调中请求动态跳转到 `target` 状态 ID     |
| `mr_xfsm_state(fsm)`                                    | 获取当前活动叶状态 ID（未启动时为 `MR_XFSM_STATE_NONE`） |
| `mr_xfsm_state_name(fsm, state)`                        | 获取状态 ID 对应的名称字符串                             |
| `mr_xfsm_in_state(fsm, state)`                          | 判断当前是否处于 `state` 或其任意子状态内                |
| `mr_xfsm_is_started(fsm)` / `mr_xfsm_is_busy(fsm)`      | 查询启动状态与 RTC 忙状态                                |
| `mr_xfsm_queue_count(fsm)` / `mr_xfsm_defer_count(fsm)` | 查询事件队列与延迟队列当前条数                           |
| `MR_XFSM_NAME(fsm)` / `MR_XFSM_PRIV(fsm)`               | 获取状态机实例名称字符串与用户私有指针                   |

## 注意事项

- 状态 ID `0` 保留为 `MR_XFSM_STATE_NONE`，业务状态枚举必须从 `1` 开始；信号 ID
  `0` 保留为 `MR_XFSM_SIG_ANY`，投递/派发/延迟事件时传入 `0` 会返回 `-MR_EINVAL`。
- `.init` 与 `.initial` 指定的初始子状态必须是当前状态的严格后代状态；若状态继承树深度超过
  `MR_CFG_XFSM_MAX_DEPTH` 或存在环路，XFSM 会确定性返回 `-MR_ELOOP`
  并在启动失败时自动回滚已进入的状态。
- `MR_XFSM_RULES(...)` 使用 C99 静态复合字面量，在纯 C99/C11 源文件中常驻
  `.rodata`；若业务文件以 C++ 编译，可改为先定义独立的
  `static const mr_xfsm_rule_t xxx_rules[]` 数组再赋值
  `.rules = { xxx_rules, MR_ARRAY_SIZE(xxx_rules) }`。
