# 上层组件（Modules）

上层组件基于 mrX
内核服务与驱动模型构建，提供固件引导与升级、密码学算法、远程过程调用、系统跟踪、事件总线、健康监督、链路多路复用、分层状态机、掉电安全存储及
RISC-V32 虚拟机等业务级能力。所有组件均通过 `MR_USE_MODULE_*` 配置宏按需裁剪。

## 模块列表

| 模块                 | 说明                                                        | 文档                             |
|----------------------|-------------------------------------------------------------|----------------------------------|
| 启动与升级 Xboot     | A/B 分区启动、镜像校验、自动回退与 Recovery                 | [xboot.md](xboot/xboot.md)       |
| 密码算法 Crypto      | SHA-256、HMAC-SHA-256 与 NIST P-256 / ECDSA 验签            | [crypto.md](crypto/crypto.md)    |
| 远程过程调用 Xrpc    | 二进制帧协议、异步会话管理、订阅流与 IDL 代码生成           | [xrpc.md](xrpc/xrpc.md)          |
| 可扩展跟踪 XTrace    | 可插拔协议编码（CTF / SystemView）与异步 Pull + Notify 输出 | [xtrace.md](xtrace/xtrace.md)    |
| 扩展事件总线 XBus    | 域隔离发布订阅事件总线（STATE 快照与 QUEUE 拉取订阅）       | [xbus.md](xbus/xbus.md)          |
| 系统健康监督 XHealth | 业务心跳超时检测、故障防抖、局部自愈与看门狗门控            | [xhealth.md](xhealth/xhealth.md) |
| 轻量链路复用 XMux    | 载体无关的 COBS 成帧、CRC16/32 校验与优先级通道多路复用     | [xmux.md](xmux/xmux.md)          |
| 分层状态机 XFSM      | 分层状态机（LCA 迁移、Guard、事件队列与精确延迟队列）       | [xfsm.md](xfsm/xfsm.md)          |
| 掉电安全存储 XStore  | 只追加多扇区掉电安全 KV 存储（CRC32、GC 与默认值）          | [xstore.md](xstore/xstore.md)    |
| 虚拟机 XVM           | 嵌入式指令步进虚拟机、MMIO 映射与 RISCV32 ISA 后端          | [xvm.md](xvm/xvm.md)             |
| XVM 调试器 Debug     | XVM 单步门控、地址断点与探针调试接口                        | [debug.md](xvm/debug.md)         |
| XVM GDB 桩           | 基于 RSP 协议的远程 GDB 调试服务端                          | [gdb.md](xvm/gdb.md)             |

## 相关文档

- 框架接入与编译配置见 [框架使用指南](../usage.md)。
- 内核服务与基础容器见 [内核服务总览](../kernel/README.md)。
- Xrpc IDL 代码生成工具见 [xrpc-idl 文档](../scripts/xrpc-idl/xrpc-idl.md)。
