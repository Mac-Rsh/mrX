# 远程过程调用（Xrpc）

基于二进制帧协议的轻量远程过程调用框架：对端发起请求帧，本机按 `service/method`
查表分发到方法入口并回送响应；同时支持单向消息、周期性订阅推送与本地外部会话提交。方法参数与返回值的编解码由
IDL 工具链从 `.idl` 描述文件自动生成。

| 项目   | 说明                                                                                                                                                                                            |
|--------|-------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| 功能宏 | `MR_USE_MODULE_XRPC`（可选 `MR_USE_MODULE_XRPC_HOOK`、`MR_USE_MODULE_XRPC_SELF_DESC`）                                                                                                          |
| 头文件 | `<mrX/modules/xrpc/mr_xrpc.h>`                                                                                                                                                                  |
| 依赖   | [FIFO](../../kernel/fifo.md)、[哈希表](../../kernel/hashmap.md)、[软定时器](../../kernel/timer.md)、[对象系统](../../kernel/object.md)、[内存分配](../../libc/malloc.md)（仅 `mr_xrpc_create`） |
| 测试   | `test/modules/xrpc/xrpc.c`、`test/modules/xrpc/xrpc.idl`                                                                                                                                        |

## 配置

| 配置项                             | 类型 | 默认值 | 说明                                                                             |
|------------------------------------|------|--------|----------------------------------------------------------------------------------|
| `MR_USE_MODULE_XRPC`               | bool | n      | 启用 Xrpc 核心（自动选中 `MR_USE_TIMER`）                                        |
| `MR_USE_MODULE_XRPC_HOOK`          | bool | n      | 启用执行器 `wakeup`/`suspend` 事件钩子                                           |
| `MR_USE_MODULE_XRPC_SELF_DESC`     | bool | n      | 将编译后的 IDL 描述嵌入 ROM 并自动注册自描述读取方法                             |
| `MR_CFG_XRPC_SELF_DESC_CHUNK_SIZE` | int  | 128    | 单次自描述响应最大负载字节数，范围 16~1024                                       |
| `MR_CFG_XRPC_CALL_BUCKET_NUM`      | int  | 16     | 方法哈希表桶数，范围 1~1024                                                      |
| `MR_CFG_MODULE_XRPC_SESSION_NUM`   | int  | 2      | 预分配远端执行会话数，范围 1~1024；会话本身不含大 payload 缓冲                   |
| `MR_CFG_MODULE_XRPC_SUBS_NUM`      | int  | 2      | 独立订阅控制块数量，范围 0~1024；与执行会话解耦，等待期间不占用响应缓冲          |
| `MR_CFG_MODULE_XRPC_POOL_SIZE`     | int  | 1024   | 静态负载/帧缓冲池字节数，范围 64~1048576；按方法实际 `req_size`/`resp_size` 切分 |
| `MR_CFG_MODULE_XRPC_FIFO_SIZE`     | int  | 256    | 接收 FIFO 字节数，范围 24~1048576（至少容纳 24 字节帧头）                        |

## 快速上手

### 1. 定义 IDL 并生成编解码代码

在 `.idl`
文件中声明服务与方法（完整语法与参数说明见 [xRPC IDL 脚本指南](../../scripts/xrpc-idl/xrpc-idl.md)）：

```idl
service calculator @1 {
    add  @0 (left: i32, right: i32) -> (sum: i32);
    echo @1 (message: u8<48>) -> (message: u8<48>);
};
```

在仓库根目录执行工具链生成头文件 `mr_xrpc_idl.h` 与编解码源文件（不要手动编辑生成文件）：

```bash
python ./scripts/cli.py xrpc-idl -i ./app/xrpc/calculator.idl -o ./app/generated/include/mrX/modules/xrpc -c ./app/generated/xrpc_idl.c --no-cpp
```

### 2. 实现方法入口并驱动收发

`<mrX/modules/xrpc/mr_xrpc.h>` 会自动引入生成的 `mr_xrpc_idl.h`，使用前需先通过
`mr_user_init()` 完成模块级方法表注册：

```c
#include <mrX/modules/xrpc/mr_xrpc.h>
#include <mrX/libc/mr_string.h>

static mr_xrpc_t xrpc;

static mr_ssize_t my_send(void *priv, const void *buf, mr_uint32_t size) {
    /* 返回实际接受字节数；返回 0 表示传输忙，负数表示错误 */
    return transport_write(priv, buf, size);
}

static const mr_xrpc_ops_t my_ops = {
    .send = my_send,
    .flush = MR_NULL,
};

MR_XRPC(calculator, add) {
    response->sum = request->left + request->right;
    return 0; /* 非负返回值作为结果码，框架自动编码 response */
}

MR_XRPC(calculator, echo) {
    response->message.size = request->message.size;
    mr_memcpy(response->message.data, request->message.data, request->message.size);
    return 0;
}

mr_err_t xrpc_setup(void *transport) {
    return mr_xrpc_init(&xrpc, &my_ops, transport);
}

/* 主循环或调度线程中调用 */
mr_ssize_t xrpc_pump(const void *rx_buf, mr_uint32_t rx_size) {
    mr_ssize_t accepted = 0;
    if (rx_size != 0U) {
        accepted = mr_xrpc_input(&xrpc, rx_buf, rx_size);
    }
    (void)mr_xrpc_execute(&xrpc);
    (void)mr_xrpc_poll(&xrpc);
    return accepted;
}
```

## 核心机制与约束

### 帧协议与消息类型

帧由 24 字节紧凑头部、变长负载与可选 2 字节尾部校验组成；线上所有多字节字段（含帧头、校验尾、变长数组前缀与
IDL 多字节标量/枚举）统一采用**小端序（Little-Endian）**传输。框架通过
`MR_XRPC_BIG_ENDIAN` 自动识别宿主字节序（可由编译选项覆写）：小端架构下零开销直通，大端架构下复用
`MR_BSWAP16/32/64` 自动完成收发转换：

| 偏移 | 字段           | 类型  | 说明                                                                           |
|------|----------------|-------|--------------------------------------------------------------------------------|
| 0    | `header[2]`    | u8[2] | 同步字 `'M'`、`'R'`                                                            |
| 2    | `version`      | u8    | 发送端固定填 `1`                                                               |
| 3    | `type`         | u8    | 消息类型（见下表）                                                             |
| 4    | `flags`        | u16   | `MR_XRPC_FRAME_FLAG_CHECKSUM`（bit0）：负载后附 Fletcher-16 校验尾             |
| 6    | `hdr_checksum` | u16   | 头部 Fletcher-16 校验值（计算时本字段按 `0` 处理）                             |
| 8    | `session`      | u32   | 会话 ID，由发起方分配，响应原样回传                                            |
| 12   | `service`      | u16   | 服务 ID                                                                        |
| 14   | `method`       | u16   | 方法 ID                                                                        |
| 16   | `payload_size` | u32   | 负载字节数                                                                     |
| 20   | `value`        | u32   | 联合字段：订阅周期（ms，bit31 为连续标志）或响应结果码                         |
| 24   | `payload`      | 变长  | IDL 编码负载；定长数组 `T[N]` 无前缀，变长数组 `T<N>` 带元素计数前缀并校验上限 |
| 尾部 | `checksum`     | u16   | 负载 Fletcher-16 校验和（仅 `flags` bit0 置位时存在）                          |

| 消息类型                  | 方向 | 语义                                                  |
|---------------------------|------|-------------------------------------------------------|
| `MR_XRPC_MSG_REQUEST`     | 请求 | 调用方法并返回 `RESPONSE` 帧                          |
| `MR_XRPC_MSG_RESPONSE`    | 响应 | 本机发送器生成；输入侧解析后不作为可执行请求分发      |
| `MR_XRPC_MSG_ONEWAY`      | 请求 | 调用方法但不回送任何响应帧                            |
| `MR_XRPC_MSG_SUBSCRIBE`   | 请求 | 建立周期性订阅，应答后按 `value` 周期推送 `STREAM` 帧 |
| `MR_XRPC_MSG_UNSUBSCRIBE` | 请求 | 按 `session` ID 退订（负载必须为空）                  |
| `MR_XRPC_MSG_STREAM`      | 推送 | 本机订阅发送器生成；输入侧解析后不作为可执行请求分发  |

### 方法入口、延迟应答与订阅

- **全局方法表**：`MR_XRPC_EXPORT` 将方法放入 `mr_xrpc` 链接段，由
  `MR_INIT_LEVEL_MODULE` 阶段的 user-initcall 构建哈希表，因此必须在执行
  `mr_user_init()` 后才能分发请求。
- **结果码语义**：`MR_XRPC(service, method)` 返回非负值时自动打包 `response`
  ；返回负数时丢弃 `response` 并回送空负载错误帧。
- **延迟应答（Hold）**：方法内可调用 `mr_xrpc_session_hold(session)`
  脱离入口延迟处理，后续在任意上下文通过 `mr_xrpc_session_reply(session, result)`
  应答或 `mr_xrpc_session_drop(session)` 静默放弃。成功 `reply` 后不得再访问该会话。
- **订阅机制**：`SUBSCRIBE` 的周期为 `0` 返回 `-MR_EINVAL`；置位
  `MR_XRPC_SUBSCRIBE_CONTINUOUS`（bit31）后每轮 `STREAM` 发送完成即重新入队等待下次
  `mr_xrpc_poll()`。若某轮 `STREAM` 返回 `0` 且编码后语义负载为空（如全部变长数组
  `.size == 0`），该轮不发送空帧并直接等待下一周期。订阅由独立的 `mr_xrpc_sub_t`
  控制块管理，与执行会话 `mr_xrpc_session_t` 解耦，等待期间仅保留解码后的请求参数、不占用响应缓冲，单会话配置（
  `SESSION_NUM == 1`）也可正常订阅。

### 内外 Xrpc 可见性、外部 Session、自描述与钩子

- **单表内外可见性**：所有方法统一注册在一张全局方法表 `mr_xrpc_call_t`
  中，通过 `flags`（`MR_XRPC_CALL_LOCAL` / `MR_XRPC_CALL_REMOTE` /
  `MR_XRPC_CALL_PUBLIC`）区分内 Xrpc（本地 / XVM）与外 Xrpc（串口 / 网络）访问权限；
  远端帧仅能调用含 `REMOTE` 标志的方法，`mr_xrpc_submit()` 仅能调用含 `LOCAL`
  标志的方法，也可通过 `mr_xrpc_access_set()` 按实例进一步收敛权限。未授权或不存在的方法统一返回
  `-MR_ENOSYS`。
- **外部 Session（内 Xrpc）**：本地组件或 XVM 可通过 `mr_xrpc_session_init()` 配合
  `mr_xrpc_session_set_request()` / `mr_xrpc_session_set_response()`
  绑定调用方自有缓冲（按方法实际需求大小即可，不再内嵌全量 union），再调用
  `mr_xrpc_submit()` 提交给执行器（优先级高于远端 FIFO）。结果通过 `ops->complete`
  交付，调用方读取后调用
  `mr_xrpc_session_consume()` 消费（一次性请求随后触发 `ops->release`
  回收，订阅则继续下一轮），或调用 `mr_xrpc_session_cancel()` 取消。
- **自描述（Self-Desc）**：启用 `MR_USE_MODULE_XRPC_SELF_DESC` 后，`idl.c` 会嵌入
  `MRID` 开头的二进制描述（自动过滤仅 `local` 的内部方法）并自动导出内部查询方法；Host
  从 `offset = 0` 开始分片拉取（每片最多
  `MR_CFG_XRPC_SELF_DESC_CHUNK_SIZE` 字节），直至收到 0 字节响应。
- **执行器钩子（Hook）**：启用 `MR_USE_MODULE_XRPC_HOOK` 后可通过
  `mr_xrpc_hook_set()` 注册 `wakeup`/`suspend` 回调，分别针对
  `MR_XRPC_EVENT_EXECUTE` 和 `MR_XRPC_EVENT_POLL` 独立上报，推荐配合初始值为 0
  的信号量驱动工作线程。

### 内部职责划分

- 请求长度保存在 `session->request.size`，IDL 解码不依赖传输游标；接收偏移由
  `xrpc->recv.off` 管理，发送帧长度及偏移由 `xrpc->send.xfer` 管理。
- 帧头解码只处理同步、校验和协议字段；session 接收准备负责方法查找、访问检查与缓冲申请。
- session 执行区分方法调用与订阅控制；结果发布与交付、回收分阶段完成。发送器继续在独占发送权内构建帧，以复用空负载帧缓冲区。

### 生命周期、并发与传输约束

- **对象生命周期与删除契约**：`ops`、`priv` 与 `hook` 仅保存指针，须在最终 release
  前保持有效；
  `mr_xrpc_del()` 会先置 `dying` 拒绝新工作、清理待处理队列并归还初始引用，若存在
  `hold`
  住的会话或外部引用，最终释放延后至最后一个引用归还。调用方须保证在
  `mr_xrpc_execute()` /
  `mr_xrpc_poll()` / `mr_xrpc_flush()` / `mr_xrpc_input()` 执行期间持有有效对象引用（可通过
  `mr_xrpc_get()` / `mr_xrpc_put()` 保活），且不要在同步业务回调或 `ops` 回调内直接调用
  `mr_xrpc_del()` 销毁同一实例。
- **传输忙、背压与退订可用性**：`ops->send` 返回 `0` 时，未发完的帧保留在发送游标中，
  `mr_xrpc_execute()` 返回 `-MR_EAGAIN`，后续调用 `mr_xrpc_flush()` 续发（已发字节不重发）。
  远端 `mr_xrpc_session_hold()` 最多占用 `MR_CFG_MODULE_XRPC_SESSION_NUM - 1`
  个槽位（超限返回
  `-MR_EBUSY`，单槽配置下不允许远端 `hold`），避免延迟应答独占全部槽位并饿死
  `UNSUBSCRIBE`；
  静态池耗尽时对请求直接回复 `-MR_ENOMEM` 而不阻塞队首。但底层发送背压仍可能暂时占用最后一个槽位，
  因此退订的及时性仍受传输层排空能力约束。
- **截断帧恢复范围**：帧头通过校验但业务/容量拒绝（如 `-MR_ENOSYS`、`-MR_ENOMEM`、
  `-MR_EINVAL`）时，
  解析器消费 24B 帧头后立即回错并停留在 `SYNC` 状态，通过零拷贝滑窗自动跳过残余字节并同步到下一合法帧头；
  但帧头已被接纳进入 `PAYLOAD` / `CHECKSUM` 后，解析器仍按声明长度等待负载与校验尾，若链路中途断开导致半帧残留，
  需要由传输层/调用方采取超时重置或重连策略。
- **并发与中断安全**：Xrpc 不自建线程；`mr_xrpc_execute()` 的帧解析阶段不可重入，同一
  Xrpc 对象的 `execute`/`poll`/`flush` 可串行驱动（若 `execute` 与 `poll`
  分线程驱动，发送通道由内部
  `send.running` 串行化）。`mr_xrpc_input()` 仅在满足 FIFO 单生产者约束且同步
  `hook->wakeup`
  允许当前上下文时才可调用。

## API 速查

| 分组       | API                                                | 说明                                                                               |
|------------|----------------------------------------------------|------------------------------------------------------------------------------------|
| 生命周期   | `mr_xrpc_init(xrpc, ops, priv)`                    | 初始化静态 Xrpc 对象（仅外部 session 时 `ops` 可为 `MR_NULL`）                     |
| 生命周期   | `mr_xrpc_create(ops, priv)`                        | 动态分配并初始化 Xrpc 对象                                                         |
| 生命周期   | `mr_xrpc_del(xrpc)`                                | 置 `dying` 并归还初始引用                                                          |
| 生命周期   | `mr_xrpc_get(xrpc)` / `mr_xrpc_put(xrpc)`          | 增加 / 释放对象引用计数                                                            |
| 收发与驱动 | `mr_xrpc_input(xrpc, data, size)`                  | 将字节写入接收 FIFO（全写或全拒，满时返回 `-MR_EAGAIN`）                           |
| 收发与驱动 | `mr_xrpc_execute(xrpc)`                            | 优先处理外部 pending session，再解析并分发远端帧，末轮调用 `flush`                 |
| 收发与驱动 | `mr_xrpc_flush(xrpc)`                              | 续发未完成的帧与就绪队列并调用 `ops->flush`                                        |
| 收发与驱动 | `mr_xrpc_poll(xrpc)`                               | 驱动到期或连续模式下的订阅推送                                                     |
| 内部会话   | `mr_xrpc_session_hold(session)`                    | 在方法入口内持有会话以延迟应答（远端上限 `SESSION_NUM - 1`，超限返回 `-MR_EBUSY`） |
| 内部会话   | `mr_xrpc_session_reply(session, result)`           | 完成持有会话的应答                                                                 |
| 内部会话   | `mr_xrpc_session_drop(session)`                    | 放弃持有的会话（不发送响应）                                                       |
| 外部会话   | `mr_xrpc_session_init(session, ops, owner)`        | 清零并初始化外部 session                                                           |
| 外部会话   | `mr_xrpc_submit(xrpc, session)`                    | 提交外部 session 到执行器队列                                                      |
| 外部会话   | `mr_xrpc_session_consume(session)`                 | 消费外部 session 的一次完成结果                                                    |
| 外部会话   | `mr_xrpc_session_cancel(session)`                  | 取消外部 session（若已 hold 则等待 `reply`/`drop` 后释放）                         |
| 方法与钩子 | `MR_XRPC(service, method)` / `MR_XRPC_EXPORT(...)` | 定义方法入口 / 导出自定义编解码方法                                                |
| 方法与钩子 | `mr_xrpc_hook_set(xrpc, hook)`                     | 注册 `wakeup`/`suspend` 调度钩子                                                   |

**常见错误码**：`-MR_EAGAIN`（FIFO 满或 `send` 忙）、`-MR_EBUSY`（远端 `hold` 槽位达上限）、
`-MR_EINVAL`（校验和错、解码失败、订阅周期为
0 或外部请求非法）、`-MR_ENOMEM`（负载超会话缓冲、静态池不足或订阅槽耗尽）、
`-MR_ENOENT`（对象已
`dying` 或退订会话不存在）、`-MR_EEXIST`（重复订阅同 ID）、`-MR_ENOSYS`
（方法未注册、无访问权限或无传输
ops 时调用 `input`）、`-MR_EPERM`（错误状态下操作 session）。

## 内部实现

核心实现位于 `modules/xrpc/xrpc.c`（自旋锁 `xrpc->lock` 仅保护队列与会话状态迁移，IDL
编解码与用户回调均在锁外执行）。

```mermaid
flowchart TB
    remote["远端: mr_xrpc_input 写 FIFO"] --> next["mr_xrpc_execute (本地快照优先)"]
    local["外部: mr_xrpc_submit"] --> next
    next -->|远端帧| parse["frame_parse: SYNC -> PAYLOAD -> CHECKSUM"]
    next -->|外部会话| dispatch["session_dispatch"]
    parse --> dispatch
    dispatch -->|REQUEST/ONEWAY/SUBSCRIBE| decode["查表并 decode"]
    dispatch -->|STREAM| invoke["invoke"]
    decode --> invoke
    invoke -->|hold| held["HELD: 等待 reply / drop"]
    held -->|reply| respond["session_respond: encode 并入队"]
    held -->|drop| done["DONE -> RELEASING"]
    invoke -->|直接返回| respond
    respond -->|STREAM 空负载且 ret=0| waiting["WAITING: 等待下轮 poll"]
    respond -->|就绪| finish["session_finish: complete 交付"]
    finish -->|发送/消费完成| check{"一次性还是订阅?"}
    check -->|一次性| done
    check -->|订阅| waiting
    waiting -->|timer 到期| poll["mr_xrpc_poll -> 下一轮 STREAM"]
```

- **接收状态机**（`frame_parse`）：`SYNC` 阶段通过 `mr_fifo_read_claim()` +
  `mr_memchr()`
  零拷贝跳过非同步字字节，命中 `'M'` 后窥探 24 字节头校验；头部通过后从
  `session_free`
  申请会话（槽满则保留帧头等待背压恢复，池满或业务拒绝则消费帧头后立即回错并停留在
  `SYNC`）。
  有效帧进入 `PAYLOAD`（及可选 `CHECKSUM`）收齐后投递分发。
- **订阅定时**（`subs_timer_entry`）：软定时器按最近 `deadline`
  排序触发（采用回绕安全的半区间比较），到期后将订阅会话移入就绪链表并触发
  `MR_XRPC_EVENT_POLL` 唤醒。
