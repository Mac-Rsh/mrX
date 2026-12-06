# 掉电安全键值存储（XStore）

轻量级掉电安全 Flash 键值（KV）存储模块，基于只追加多扇区日志与双阶段提交设计，提供
CRC32 完整性校验、单键原子更新、自然磨损均衡、自动垃圾回收、默认值回退及可选静态 RAM
索引缓存，支持标准 NOR Flash 与大页单次编程 SLC NAND。

| 项目   | 说明                                                                                                                       |
|--------|----------------------------------------------------------------------------------------------------------------------------|
| 功能宏 | `MR_USE_MODULE_XSTORE`                                                                                                     |
| 头文件 | `<mrX/modules/xstore/mr_xstore.h>`                                                                                         |
| 依赖   | [对象系统](../../kernel/object.md)、[动态内存](../../libc/malloc.md)（`mr_xstore_create`）、[字符串](../../libc/string.md) |
| 测试   | `test/modules/xstore/xstore.c`                                                                                             |

## 配置

| 配置项                        | 类型 | 默认值 | 说明                                                                                                          |
|-------------------------------|------|--------|---------------------------------------------------------------------------------------------------------------|
| `MR_USE_MODULE_XSTORE`        | bool | n      | 启用 XStore 掉电安全键值存储模块                                                                              |
| `MR_CFG_XSTORE_KEY_MAX`       | int  | 64     | 键字符串最大字节长度（不含结尾 `\0`，范围 `8..255`）                                                          |
| `MR_CFG_XSTORE_CHUNK_SIZE`    | int  | 64     | 流式 CRC 计算、值比对与 GC 搬移使用的栈缓冲区大小（字节，范围 `64..512`）                                     |
| `MR_CFG_XSTORE_CACHE_SIZE`    | int  | 32     | 每个 XStore 实例内嵌的静态 RAM 索引槽位数（每槽 12 字节，`0` 表示禁用，范围 `0..1024`）                       |
| `MR_USE_MODULE_XSTORE_NAND`   | bool | n      | 启用大页单次编程（NOP=1）NAND 模式，将记录体与提交尾页打包后一次编程                                          |
| `MR_CFG_XSTORE_PAGE_BUF_SIZE` | int  | 2048   | NAND 页暂存缓冲区容量（字节，范围 `512..4096`，须不小于 NAND 的页编程大小，依赖 `MR_USE_MODULE_XSTORE_NAND`） |

## 快速上手

```c
#include <mrX/modules/xstore/mr_xstore.h>

static mr_xstore_t app_store;

/* 1. 实现底层 Flash 读写擦与可选锁接口 */
static mr_ssize_t flash_read(void *priv, mr_uint64_t offset, void *buf, mr_size_t size) {
    (void)priv;
    /* 从物理偏移 offset 读取 size 字节到 buf，成功返回读取字节数，失败返回负错误码 */
    return (mr_ssize_t)size;
}

static mr_ssize_t flash_program(void *priv, mr_uint64_t offset, const void *buf, mr_size_t size) {
    (void)priv;
    /* 按 program_size 对齐向 offset 写入 size 字节 */
    return (mr_ssize_t)size;
}

static mr_err_t flash_erase(void *priv, mr_uint64_t offset, mr_uint64_t size) {
    (void)priv;
    /* 擦除从 offset 开始、长度为 size 的扇区，成功返回 0 */
    return 0;
}

static const mr_xstore_ops_t store_ops = {
    .read = flash_read,
    .program = flash_program,
    .erase = flash_erase,
    .lock = MR_NULL,
    .unlock = MR_NULL,
};

/* 2. 可选：定义只读默认键值表（绑定期间须保持有效） */
static const mr_uint32_t default_baud = 115200U;
static const mr_xstore_default_t store_defaults[] = {
    {.key = "uart.baud", .val = &default_baud, .len = sizeof(default_baud)},
    {.key = "dev.name", .val = "mrX-node", .len = 8U},
};

void app_xstore_demo(void) {
    mr_xstore_config_t cfg = {
        .offset = 0x00100000ULL,
        .size = 16U * 1024U,          /* 分区总大小：至少 2 个扇区 */
        .sector_size = 4096U,         /* 擦除扇区大小 */
        .program_size = 4U,           /* 最小编程粒度（2 的幂） */
        .erased_value = {0xFF, 0xFF, 0xFF, 0xFF},
        .defaults = store_defaults,
        .default_count = 2U,
    };
    mr_uint32_t baud = 0;

    if (mr_xstore_init(&app_store, &cfg, &store_ops, MR_NULL) != 0) {
        return;
    }

    /* 未写入过时读取将自动回退到默认值 */
    mr_xstore_read(&app_store, "uart.baud", &baud, sizeof(baud));

    /* 覆盖写入并掉电安全提交 */
    baud = 921600U;
    mr_xstore_write(&app_store, "uart.baud", &baud, sizeof(baud));

    /* 删除覆盖值后将恢复返回默认值 115200 */
    mr_xstore_remove(&app_store, "uart.baud");
}
```

## 核心机制与约束

1. **Flash 几何与配置约束**：
    - `program_size` 必须为 2 的幂；未启用 `MR_USE_MODULE_XSTORE_NAND` 时上限为
      64 字节，启用后上限为 `MR_CFG_XSTORE_PAGE_BUF_SIZE`。
    - `sector_size` 必须为 `program_size` 的整数倍；`size` 必须为 `sector_size`
      的整数倍且至少包含 **2 个扇区**（需保留空闲扇区用于 GC 迁移）。
    - 单扇区容量必须足以容纳扇区头、最短记录与 `GC_DONE` 标记记录；总扇区数及总可用字节数不得超过
      `MR_UINT32_MAX`。
    - `erased_value[4]` 用于描述擦除后的 4 字节周期填充值（NOR/NAND 通常全为
      `0xFF`，部分嵌入式 Flash 为 `0x00`）。
2. **掉电安全与异常恢复**：
    - 每条记录在 NOR 模式下先写入记录头与键值负载，再写入独立对齐的提交尾（commit
      trailer）；在 NAND 模式下通过实例内 `page_buf` 按页打包后单次编程，避免同页多次写入违反
      ECC/NOP=1 约束。
    - 若写入中途掉电导致记录未完整提交、CRC32
      校验失败或活动扇区尾部存在非擦除态残留，挂载时会自动识别为撕裂写并封存当前扇区，后续写入或调用
      `mr_xstore_gc_step()` 时完成清理恢复。
3. **垃圾回收与非阻塞写入**：
    - 写入相同键值时会自动检测跳过（去重），减少不必要的 Flash 擦写。
    - `mr_xstore_write()` 在当前扇区空间不足或需要恢复时会自动触发扇区切换或
      GC；若希望严格控制单次调用延迟，可使用 `mr_xstore_try_write()`（无法直接写入时返回
      `-MR_EAGAIN`），并在空闲任务中调用 `mr_xstore_gc_step()` 逐步推进恢复或回收。
4. **默认值表与空值语义**：
    - `mr_xstore_read()` 传入 `buf = MR_NULL` 可仅查询值的字节长度；支持写入
      `len = 0`（`val = MR_NULL`）的空值键。
    - 绑定 `defaults` 表后，`mr_xstore_read()`、`mr_xstore_exists()` 与
      `mr_xstore_foreach()` 会自动合并默认值；`mr_xstore_remove()`
      删除已覆盖的键后，该键会回退至默认值（对仅存在于默认值表中而未被覆盖的键执行删除不会移除默认值）。
5. **并发与回调约束**：
    - 若多任务或中断上下文共用同一实例，须在 `mr_xstore_ops_t` 中提供 `lock` /
      `unlock` 回调。
    - `mr_xstore_foreach()` 在持有存储锁期间调用 `iter` 回调，回调内不得修改
      store 或以非递归锁重入同一 store；回调返回非 `0` 值时立即提前终止遍历并将该返回值透传给调用方。

## API 速查

### 初始化与生命周期

| API                                        | 说明                                                     |
|--------------------------------------------|----------------------------------------------------------|
| `mr_xstore_init(store, config, ops, priv)` | 静态初始化并挂载 XStore 实例                             |
| `mr_xstore_create(config, ops, priv)`      | 动态分配并挂载 XStore 实例                               |
| `mr_xstore_del(store)`                     | 销毁 XStore 实例（静态对象解除初始化，动态对象释放内存） |
| `mr_xstore_get(store)`                     | 增加实例引用计数                                         |
| `mr_xstore_put(store)`                     | 减少实例引用计数，归零时触发对象释放                     |

### 键值操作与维护

| API                                          | 说明                                                           |
|----------------------------------------------|----------------------------------------------------------------|
| `mr_xstore_write(store, key, val, len)`      | 写入或更新键值（必要时自动执行扇区切换、恢复与 GC）            |
| `mr_xstore_try_write(store, key, val, len)`  | 尝试写入键值；若当前扇区空间不足或需恢复则返回 `-MR_EAGAIN`    |
| `mr_xstore_read(store, key, buf, size)`      | 读取键值并返回实际长度；`buf` 为 `MR_NULL` 时仅返回长度        |
| `mr_xstore_remove(store, key)`               | 删除键的持久化覆盖值（存在默认值时恢复为默认值）               |
| `mr_xstore_exists(store, key)`               | 判断键是否存在（含持久化值与默认值）                           |
| `mr_xstore_foreach(store, iter, param)`      | 遍历所有有效键（含默认值），回调返回非 `0` 时提前停止          |
| `mr_xstore_defaults(store, defaults, count)` | 运行期替换绑定的默认值表（表内容须在绑定期间保持有效）         |
| `mr_xstore_gc_step(store)`                   | 执行单步空间维护（执行挂起恢复、切换空闲扇区或回收一个旧扇区） |
| `mr_xstore_clear(store)`                     | 清空所有持久化数据并重建初始扇区（保留默认值回退）             |
| `mr_xstore_stat(store, stat)`                | 获取扇区数、活动扇区序号、已用/可用空间及有效键数量等统计信息  |

## 内部实现

- **扇区与记录布局**：每个扇区头部包含魔数、版本号、单调递增序列号 `seq` 与头部
  CRC32；数据区依次追加变长记录，每条记录由记录头（魔数、标志位、键长度、值长度）、键字符串、值数据以及携带整体
  CRC32 的提交尾组成，从而保证顺序扫描即可重建任意掉电现场。
- **静态 RAM 索引缓存**：启用 `MR_CFG_XSTORE_CACHE_SIZE > 0` 时，实例内维护开放寻址哈希缓存（存储
  `hash`、扇区号与扇区内偏移），容量足够容纳全部有效键时查询为 $O (1)$
  ；若键数量超出缓存槽位，自动优雅退化为带缓存加速的扇区回溯扫描，不依赖动态堆分配。
- **核心源码**：`modules/xstore/xstore.c`。
