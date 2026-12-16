# Sections 注册段脚本

## 用途

`sections`（`scripts/plugins/sections/sections.py`）用于为 GNU ld 风格链接脚本（
`.ld`）自动注入或刷新托管段收集规则（如 `mr_initcall.*`、`mr_driver.*`
以及外部组件的自定义段），或直接生成独立的
`INSERT AFTER` / `INSERT BEFORE` 链接脚本片段，确保启用 `--gc-sections`
时注册条目不被裁剪且按段名排序聚合。Keil MDK 工程由 armlink
默认按段名连续放置同类只读段， **不要对 MDK 工程使用此命令**。

## 常用命令

```bash
# 使用仓库默认的 sections.toml 原地更新指定链接脚本
python ./scripts sections -i path/to/app.ld

# 合并 mrX 与多个外部组件的 sections.toml 一起注入
python ./scripts sections -i build/board.ld -c sections.toml -c deps/ext_rpc/sections.toml

# 生成独立的 GNU ld INSERT AFTER 片段（不修改芯片厂商原 .ld，链接时追加 -T mrx_sections.lds）
python ./scripts sections --insert-after .rodata -o build/mrx_sections.lds -c sections.toml -c deps/ext_rpc/sections.toml

# 在 CI 中校验目标脚本是否已是最新（不同步时返回非零退出码，不写文件）
python ./scripts sections -i build/board.ld -c sections.toml --check
```

## 参数说明

| 选项                      | 默认值                | 说明                                                                       |
|---------------------------|-----------------------|----------------------------------------------------------------------------|
| `-i`, `--input`           | 注入模式必填          | 目标 GNU ld 风格链接脚本（与 `--insert-after`/`--insert-before` 互斥）     |
| `-o`, `--output`          | 注入模式默认覆盖 `-i` | 输出文件路径；使用 `--insert-after`/`--insert-before` 时必填               |
| `-c`, `--config`          | `sections.toml`       | 段描述 TOML 文件，可重复传入合并；未指定时默认取仓库根目录 `sections.toml` |
| `--insert-after SECTION`  | 无                    | 生成独立片段脚本，末尾输出 `INSERT AFTER SECTION;`                         |
| `--insert-before SECTION` | 无                    | 生成独立片段脚本，末尾输出 `INSERT BEFORE SECTION;`                        |
| `--dry-run`               | 关闭                  | 仅打印统一 diff 预览，不写文件                                             |
| `--check`                 | 关闭                  | 校验输出文件是否最新，过期时打印 diff 并返回非零退出码，不写文件           |

### `sections.toml` 配置格式

```toml
[[section]]
name = "initcall"
input = "mr_initcall.*"
output = ".text"
keep = true
sort = true
comment = "Initcall"

[[section]]
name = "ext_service"
input = "ext_service.*"
output = ".ext_tables"
keep = true
sort = true
align = 4
start_symbol = "__ext_service_start"
end_symbol = "__ext_service_end"
region = "FLASH"
comment = "Ext Services"
```

字段说明：

- **必填字段**：`name`、`input`、`output`、`keep`（bool）、`sort`（bool）。
- **可选字段**：
    - `comment`：托管标记注释文本，省略时默认回退为 `name`。
    - `align`：正 2 的幂对齐字节数（如 `4`、`8`），在规则前生成
      `. = ALIGN(<align>);`。
    - `start_symbol` / `end_symbol`：合法链接器符号名，在规则前后生成
      `PROVIDE(<sym> = .);`。
    - `type`：自定义新输出段时的 GNU ld 段类型（`NOLOAD`、`DSECT`、`COPY`、`INFO`、
      `OVERLAY`），生成 `.sec (NOLOAD) :`。
    - `region` / `load_region`：自定义新输出段时的内存区域与加载区域，生成
      `} > <region>` 或 `} > <region> AT> <load_region>`。

多文件合并时，若同名段定义完全一致会自动去重；若同名段定义冲突或不同段声明了相同的
`start_symbol`/`end_symbol`，命令会直接报错。

脚本按 `output` 分组生成收集规则：

- `keep = true, sort = true` → `KEEP(*(SORT(mr_initcall.*)))`
- `keep = true, sort = false` → `KEEP(*(mr_initcall.*))`
- `keep = false, sort = true` → `*(SORT(mr_initcall.*))`
- `keep = false, sort = false` → `*(mr_initcall.*)`

## 输出与排错

脚本生成规则时会在前一行附带 `/* @mrX: <comment> */` 标记。重复执行命令时，脚本仅清理并重写带有
`@mrX:` 标记的托管条目（含其附带的 `ALIGN` / `PROVIDE`
指令），同一输出段内手写的其他规则会被完整保留。成功时输出
`Build: <linker script>` 或 `Up to date: <linker script>`。

| 常见现象                          | 排查方式                                                              |
|-----------------------------------|-----------------------------------------------------------------------|
| `Section config file not found`   | 确认在 `mrX/` 下运行，或用 `-c` 指定正确的 TOML 路径                  |
| `Missing table: [[section]]`      | 确认 TOML 使用的是数组表 `[[section]]` 而非 `[section]`               |
| `Conflicting section '...'`       | 多个 `-c` 文件中存在同名但定义不同的段，请统一名称或配置              |
| `Failed to find SECTIONS { ... }` | 确保 `-i` 指向最终交给 GNU ld 的 `.ld` 文件且包含顶层 `SECTIONS` 块   |
| 规则重复出现                      | 检查旧规则是否缺少 `/* @mrX: ... */` 标记；手写同名规则不会被自动删除 |
