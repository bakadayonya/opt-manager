# opt-manager

一个交互式的 **/opt 软件链接管理器**：把 `/opt/<软件>` 下的可执行文件（软链接）和自定义脚本包装器（`opt-manager.json` 声明）暴露到 `/opt/bin`，并用 JSON 配置持久化这份映射。

- 零外部依赖，纯 C++23（`std::filesystem` + 自带极简 JSON），编译为单个二进制。
- 交互式 REPL 支持**方向键（↑↓←→）、历史记录、Ctrl-D/EOF 退出**，也支持命令行子命令。
- 添加时区分 **不存在 / 重复 / 冲突**，冲突可半自动解决（覆盖 / 跳过 / 重命名）。

## 为什么

把软件解压到 `/opt/<软件>` 后，通常希望 `PATH` 里多一个统一入口目录 `/opt/bin`。手工 `ln -s` 容易记不住、重复或撞名。`opt-manager` 负责发现、创建、校验、持久化这些链接，并在配置损坏或链接被误删后一键重建。

## 构建

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
# 产物: build/opt-manager
```

可选安装：

```bash
cmake --install build --prefix "$HOME/.local"   # 安装到 ~/.local/bin
```

## 用法

```bash
# 交互模式（无参数；↑↓ 翻历史，←→ 移动光标，Ctrl-D 退出）
opt-manager

# 列出 /opt 下的软件及其可执行文件 / 脚本命令
opt-manager list

# 显示已管理链接及健康状态
opt-manager status

# 添加软件的全部可执行文件与脚本命令
opt-manager add jadx
opt-manager add jadx jadx-gui        # 只加指定名称

# 冲突时覆盖（非交互）
opt-manager add bar -y

# 把 /opt/bin 里已存在的软链接纳入管理（保留自定义链接名）
opt-manager adopt

# 修复缺失/指向错误的链接，报告孤儿链接
opt-manager sync

# 清空 /opt/bin 并从配置重建
opt-manager rebuild -y

# 移除某软件的全部链接，或指定链接
opt-manager remove jadx
opt-manager remove jadx jadx-gui
```

### 选项

| 选项 | 说明 |
| --- | --- |
| `--config <文件>` | 配置文件路径（默认 `~/.config/opt-manager/config.json`，遵循 `XDG_CONFIG_HOME`） |
| `--opt <目录>` | 软件根目录（默认 `/opt`） |
| `--bin <目录>` | 链接目录（默认 `/opt/bin`） |
| `-y, --yes` | 非交互，冲突时覆盖 |
| `-h, --help` | 帮助 |

### 交互模式命令

```
list, ls            列出软件与可执行文件 / 脚本命令
status              显示已管理链接及状态
add <软件> [名称...]  添加软件的可执行文件 / 命令
remove <软件> [链接...] 移除链接
adopt               纳入 /opt/bin 中已存在的软链接
sync                修复链接、报告孤儿/失效
rebuild             清空 /opt/bin 并从配置重建
help, ?             帮助
quit, exit, q       退出（或 Ctrl-D / EOF）
```

### 行编辑与历史

交互模式下：

- `↑` / `↓`：浏览命令历史（最近输入的在下）。
- `←` / `→`：移动光标；`Home`/`End` 跳转行首行尾。
- `Ctrl-A`/`Ctrl-E`：行首 / 行尾；`Ctrl-K`/`Ctrl-U`：删除光标后 / 前。
- `Ctrl-W`：删除前一个单词；`Ctrl-L`：清屏。
- `Ctrl-C`：取消当前行；`Ctrl-D`（空行）或 `quit`：退出。
- 历史持久化到 `~/.config/opt-manager/history`（最多 500 条）。
- 当 stdin 非 TTY（如管道）时自动退化为普通 `getline`，方便脚本与测试。

## 三种判定

添加一个名称时，管理器依次判定：

1. **不存在**：软件目录不在 `/opt` 下，或指定的可执行文件 / 命令 / 目标不存在。
2. **重复**：链接已存在且内容一致（幂等，不会重复创建）。
3. **冲突**：链接名已被其它软件占用、或已存在同名的其它文件 / 链接。交互模式下可选择 **覆盖 [y] / 跳过 [n] / 重命名 [r]**；`-y` 直接覆盖。

`list` 会标注跨软件包的名称冲突（多个软件提供同名命令），例如：

```
[jadx]  /opt/jadx
  · jadx  [冲突: jadx, jadx-old]

[jadx-old]  /opt/jadx-old
  · jadx  [冲突: jadx, jadx-old]
```

## 软件内自定义配置（脚本包装器）

除自动发现 `bin/` 下的可执行文件外，软件目录下可放置一个 `opt-manager.json`
来声明**脚本包装器**，用于给命令加固定前缀（如 `qemu-x86_64 -L /opt/x86root`）
或固定参数。文件名为 `opt-manager.json`（`.json` 扩展名）。

### 格式

```json
{
  "prefix": ["qemu-x86_64", "-L", "/opt/x86root"],
  "commands": [
    {
      "name": "aapt2",
      "program": "/home/neko/dwork/android/t/sdk/build-tools/34.0.0/aapt2"
    },
    {
      "name": "aapt2-34",
      "program": "aapt2",
      "args": ["--verbose"]
    }
  ],
  "exclude": ["lld", "bcc_compat"]
}
```

字段说明：

| 字段 | 类型 | 必填 | 说明 |
| --- | --- | --- | --- |
| `prefix` | `string[]` | 否 | 固定前缀 argv，加在每个命令的 `program` 之前 |
| `commands` | `object[]` | 是 | 要生成的脚本命令列表 |
| `commands[].name` | `string` | 是 | 包装脚本名（放入 `/opt/bin` 的名字） |
| `commands[].program` | `string` | 是 | 实际执行的程序：绝对路径、相对路径（相对软件目录解析）、或裸命令名（走 `PATH`） |
| `commands[].args` | `string[]` | 否 | 追加在 `program` 之后的固定参数 |
| `exclude` | `string[]` | 否 | 排除自动发现的可执行文件/命令（如缺库无法运行、或已由其它软件包提供同名的） |

生成的包装脚本内容为：

```sh
#!/bin/sh

exec <prefix...> <program> <args...> "$@"
```

例如上面的配置会生成 `/opt/bin/aapt2`：

```sh
#!/bin/sh

exec qemu-x86_64 -L /opt/x86root /home/neko/dwork/android/t/sdk/build-tools/34.0.0/aapt2 "$@"
```

运行 `aapt2 version` 即等价于
`qemu-x86_64 -L /opt/x86root /home/neko/dwork/android/t/sdk/build-tools/34.0.0/aapt2 version`。
含空格或特殊字符的参数会自动加单引号转义。

## 发现规则

对 `/opt` 下每个子目录：

- 若有 `bin/` 子目录，扫描其中的**可执行文件**与**软链接**（忽略 `.bat`/`.cmd`/`.exe` 及隐藏文件）。
- 若无 `bin/`，直接扫描目录本身的可执行文件。
- 若目录里只有一个 `.jar`（如 apktool），`add` 会自动生成 `java -jar` 包装脚本。
- 若有 `opt-manager.json`，解析其中声明的脚本命令。

## 配置文件格式

`~/.config/opt-manager/config.json`：

```json
{
  "version": 1,
  "opt_dir": "/opt",
  "bin_dir": "/opt/bin",
  "entries": [
    { "link": "jadx", "target": "/opt/jadx/bin/jadx", "software": "jadx", "kind": "symlink" },
    {
      "link": "aapt2",
      "target": "/home/neko/dwork/android/t/sdk/build-tools/34.0.0/aapt2",
      "software": "android-sdk",
      "kind": "script",
      "argv": ["qemu-x86_64", "-L", "/opt/x86root", "/home/neko/dwork/android/t/sdk/build-tools/34.0.0/aapt2"]
    }
  ]
}
```

`kind` 取值：

- `symlink`：软链接，`target` 为被链接的可执行文件。
- `script`：脚本包装器，`argv` 为完整命令行前缀（不含最终的 `"$@"`）。

旧的 `wrapper` 类型（`java -jar`）会自动迁移为 `script`。

## 目录结构

```
.
├── CMakeLists.txt
├── LICENSE
├── README.md
└── src
    ├── json.hpp / json.cpp       # 极简 JSON 解析/序列化（std::expected 错误处理）
    ├── model.hpp / model.cpp     # 领域类型（Entry/Config/Software/LinkKind/Command）
    ├── fsutil.hpp / fsutil.cpp   # 文件系统工具（发现/符号链接/脚本渲染）
    ├── package.hpp / package.cpp # 软件目录 opt-manager.json 解析
    ├── config.hpp / config.cpp   # 主配置持久化（JSON 读写）
    ├── manager.hpp / manager.cpp # 核心管理器（add/remove/adopt/rebuild/sync）
    ├── line_edit.hpp / line_edit.cpp # 行编辑器（方向键/历史/EOF，raw 终端）
    ├── ui.hpp / ui.cpp           # 输出格式化与冲突标注
    ├── repl.hpp / repl.cpp       # 交互式 REPL
    ├── cli.hpp / cli.cpp         # 命令行参数解析
    └── main.cpp                  # 薄入口：解析→分发
```

## 技术要点

- **C++23**：`std::expected`（错误处理）、`std::print`/`std::format`（输出）、
  `std::span`、`std::ranges`、`std::string_view`、`std::optional`。
- **零外部依赖**：仅用标准库 + POSIX `termios`/`poll`（行编辑），自带极简 JSON。
- **分层清晰**：模型（model）→ 持久化（config/package）→ 领域逻辑（manager）→
  表现层（ui/repl/cli/line_edit）→ 入口（main），依赖单向。
- **依赖注入**：`Manager::add` 通过 `ResolveFn`/`RenameFn` 回调处理冲突，核心逻辑
  不直接读写终端，便于测试。

## 许可证

[MIT](LICENSE)
