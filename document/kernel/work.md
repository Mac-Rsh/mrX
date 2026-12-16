# 工作队列（Work）

提供可延迟执行的回调调度机制：立即工作直接进入执行链表，延时工作由工作队列内嵌软定时器到期后转入执行链表，最终在
`mr_workqueue_execute()` 调用者上下文中执行。

| 项目   | 说明                                                          |
|--------|---------------------------------------------------------------|
| 功能宏 | `MR_USE_WORK`（自动选中 `MR_USE_TIMER`）                      |
| 头文件 | `<mrX/kernel/mr_work.h>`                                      |
| 依赖   | [时钟](clock.md)、[软定时器](timer.md)、[对象系统](object.md) |
| 测试   | `test/kernel/work.c`                                          |

## 配置

| 配置项                   | 类型 | 默认值 | 说明                                                                          |
|--------------------------|------|--------|-------------------------------------------------------------------------------|
| `MR_USE_WORK`            | bool | y      | 启用工作队列模块，自动选中 `MR_USE_TIMER`                                     |
| `MR_USE_WORKQUEUE_HOOK`  | bool | n      | 启用 `wakeup` / `suspend` 生命周期钩子（`MR_USE_IRQ_DEFER_HOOK` 会选中）      |
| `MR_USE_WORK_MULTIUSER`  | bool | n      | 启用多用户默认队列绑定（平台提供 `mr_workqueue_current()`），关闭时默认不绑定 |
| `MR_USE_WORK_TRACE`      | bool | n      | 启用工作队列内核跟踪事件（依赖 `MR_USE_TRACE`）                               |
| `MR_CFG_TICK_PER_SECOND` | int  | 1000   | 系统 tick 频率（Hz），决定延时调度粒度                                        |

## 快速上手

```c
#include <mrX/kernel/mr_work.h>

static void my_work_cb(struct mr_work *work, void *param) {
    (*(int *)param)++;
}

void work_demo(void) {
    static mr_workqueue_t queue;
    static mr_work_t work;
    int count = 0;

    mr_workqueue_init(&queue);
    mr_work_init(&work, my_work_cb, &count);
    mr_work_bind(&work, &queue);

    mr_work_schedule(&work);         /* 立即入队，此时不执行回调 */
    mr_workqueue_execute(&queue);    /* 在当前上下文排空并执行回调 */

    mr_work_del(&work);
    mr_workqueue_del(&queue);
}
```

## 核心机制与约束

- **执行上下文**：工作队列本身不创建线程，所有 work 回调都在调用
  `mr_workqueue_execute()` 的上下文（主循环或专用线程）中同步执行。是否允许睡眠或阻塞取决于
  `execute()` 所在上下文。
- **立即与延时调度**：`mr_work_delayed_schedule()` /
  `mr_workqueue_delayed_work()` 的延时上限为 `MR_TICK_MAX / 2 - 1` 个
  tick（断言校验）；`tick == 0` 等价于立即调度。
- **状态与重复入队**：`MR_WORK_IS_RUNNING(_work)` 检查 `work->pending` 是否非空。
  进入回调前 work 恢复空闲，可在回调内再次提交。对已排队的 work 重复提交或调用
  `mr_work_bind()` 返回 `-MR_EBUSY`；未绑定时调用 `mr_work_schedule()` 或
  `mr_work_delayed_schedule()` 返回 `-MR_ENOENT`。
- **生命周期与绑定**：绑定不持有队列引用。显式提交成功会更新绑定，取消或执行完成后仍保留绑定。
  空闲的已绑定 work 也挂在队列中，**栈上 work 离开作用域前须调用 `mr_work_del()`**。
  直接传入队列指针或由平台提供默认队列时，调用方须保证该指针在使用时有效。
  调用者须在 `mr_workqueue_execute()` 返回前始终持有队列引用。若回调可能删除队列，
  调用者可在执行前用 `mr_workqueue_get()` 获取额外引用，返回后用 `mr_workqueue_put()` 归还。
  `mr_workqueue_del()` 置位 `dying` 后，新的绑定和提交均返回 `-MR_ENOENT`，当前批次的剩余工作继续执行。
  最后一个引用释放时，队列停用内嵌定时器并解除所有绑定，原 work 可重新绑定其他队列。
- **延时工作与动态队列的并发销毁**：工作队列依赖内嵌软定时器触发延时工作。由于底层 `mr_timer_del()` 不会等待已取出的到期回调结束，在回调刚被分发、尚未调用 `mr_workqueue_get()` 的空档期，若外部释放了动态工作队列（`mr_workqueue_create()`）的最后一个引用并触发内存释放，回调将访问到已释放的队列内存。因此，对于使用过延时工作的动态队列，调用者必须避免队列的最终释放与 tick 定时器到期检查并发执行。
- **钩子集成（`MR_USE_WORKQUEUE_HOOK`）**：`mr_workqueue_hook_set()` 仅保存 `hook`
  指针而不复制结构体。`wakeup` 在有新工作进入空闲队列时触发，`suspend` 在
  `execute()` 排空所有立即工作后触发（通过原子计数器 `depth` 抑制重复通知），典型用法是配合初值为
  0 的信号量唤醒后台工作线程。
- **多用户默认队列（`MR_USE_WORK_MULTIUSER`）**：开启后平台须实现
  `mr_workqueue_current()`，运行时调用 `mr_work_init()` /
  `mr_work_derive_init()` / `mr_work_create()` 时默认绑定其返回的队列
  （返回 `MR_NULL` 或队列正在销毁时保持未绑定），后续仍可通过 `mr_work_bind()`
  覆盖；编译期静态宏 `MR_WORK_INIT()` 不会调用该钩子。关闭该选项时默认不绑定队列。

## API 速查

### 工作队列（`mr_workqueue_t`）

| API                                                     | 说明                                                                                 |
|---------------------------------------------------------|--------------------------------------------------------------------------------------|
| `mr_err_t mr_workqueue_init(mr_workqueue_t *queue)`     | 初始化静态工作队列                                                                   |
| `mr_workqueue_t *mr_workqueue_create(void)`             | 堆上动态创建工作队列，失败返回 `MR_NULL`                                             |
| `mr_err_t mr_workqueue_del(mr_workqueue_t *queue)`      | 标记 `dying` 并归还对象引用                                                          |
| `mr_err_t mr_workqueue_execute(mr_workqueue_t *queue)`  | 排空当前立即链表并逐个执行回调                                                       |
| `mr_err_t mr_workqueue_work(queue, work)`               | 向指定队列提交立即工作                                                               |
| `mr_err_t mr_workqueue_delayed_work(queue, work, tick)` | 向指定队列提交延时工作                                                               |
| `mr_err_t mr_workqueue_hook_set(queue, hook)`           | 设置 `mr_workqueue_hook_t`（`suspend`/`wakeup`/`param`，需 `MR_USE_WORKQUEUE_HOOK`） |
| `mr_workqueue_t *mr_workqueue_current(void)`            | 获取当前上下文默认工作队列（由平台实现，需 `MR_USE_WORK_MULTIUSER`）                 |
| `mr_workqueue_get(queue)` / `mr_workqueue_put(queue)`   | 增减对象引用计数                                                                     |

### 工作项（`mr_work_t`）

| API                                             | 说明                                              |
|-------------------------------------------------|---------------------------------------------------|
| `MR_WORK_INIT(_work, _entry, _param)`           | 静态初始化 work（另有 `MR_WORK_DERIVE_INIT`）     |
| `mr_err_t mr_work_init(work, entry, param)`     | 运行时初始化静态 work（`entry` 不可为 `MR_NULL`） |
| `mr_work_t *mr_work_create(entry, param)`       | 堆上动态创建 work，失败返回 `MR_NULL`             |
| `mr_err_t mr_work_del(work)`                    | 取消排队并归还对象引用                            |
| `mr_err_t mr_work_bind(work, queue)`            | 绑定 work 到目标队列                              |
| `mr_err_t mr_work_schedule(work)`               | 立即调度到已绑定的队列                            |
| `mr_err_t mr_work_delayed_schedule(work, tick)` | 延时调度到已绑定的队列                            |
| `mr_err_t mr_work_cancel(work)`                 | 从立即/延时链表摘除                               |
| `MR_WORK_IS_RUNNING(_work)`                     | 判断 work 是否仍在排队中                          |
| `mr_work_get(work)` / `mr_work_put(work)`       | 增减对象引用计数                                  |

## 内部实现

```text
mr_work_delayed_schedule() ──► queue->tlist (按到期 tick 升序)
                                    │
                       内嵌 timer 到期 (queue_timer_entry)
                                    ▼
mr_work_schedule() ──────────► queue->list (立即执行链表)
                                    │
                       mr_workqueue_execute() 换出到局部 oplist
                                    ▼
                           解锁逐个执行 work->entry()
```

`kernel/work.c` 使用全局自旋锁 `__work_lock`（`mr_spinlock_lock_irqsave`）保护绑定和链表操作。
空闲时 `work->list` 挂在 `queue->idle`，`work->state.queue` 保存弱绑定。提交时在锁内
读取绑定、获取临时队列引用并移动链表节点。排队时 `work->pending` 保存所属队列，
延时工作复用同一块存储空间，以 `work->state.tick` 记录到期时间。
`mr_workqueue_execute()` 将当前 `queue->list` 整体换出到局部 `oplist`
后逐个出队并解锁执行回调，因此回调期间提交的新工作会进入下一轮 `execute()`
，不会引发链表迭代冲突。延时链表 `tlist` 由工作队列内嵌的 `queue->timer`
驱动，每次插入队头或到期检查后都会动态调整为距离下一个最近任务的剩余 tick
数（无延时任务时自动停止定时器）。
