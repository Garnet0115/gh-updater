# gh-updater

[English](README.md) | [日本語](README.md#日本語) | **中文** | [한국어](README.ko.md) | [Español](README.es.md)

> 本文档为机器翻译，如有出入，以英文版和日文版为准。

一款直接在 Switch 2 本机上运行的通用 GitHub 发布更新工具
（kaiHEN 自制软件）。通过 HTTPS 下载发布附件并安装到 SD 卡，
带有备份与回滚功能。无需电脑，也无需插拔 SD 卡。

## 功能

- 启动后打开 GitHub 浏览器主屏幕。关键词搜索、直接输入 URL、
  书签都可以直接加入更新候选列表
- 图形界面（日语 / English 显示，支持十字键 / 摇杆 / 触摸）。
  在无法使用帧缓冲区的环境下会回退到文本界面
- 稳定版 / 预发布版（β・α）频道切换（X 按钮）
- 检查全部工具的更新（X 按钮；不会安装任何东西）
- **自我更新**：gh-updater 本身也可以从本仓库的发布中更新
  （见下文“自我更新”）
- 字体：内置 Noto Sans CJK JP（OFL）。也可以使用自己的字体
  文件（`sdmc:/switch/gh-updater/font.ttf`）（见下文）
- **备份管理**（主屏幕）：列出并删除全部工具的备份，并可设置
  每个工具的保留上限（无限制/3/5/10）
- **文件管理**（主屏幕）：浏览 SD 卡，重命名、复制、移动、
  删除、新建文件夹。当前环境（`/kaihen`、`hbmenu.nro`）和
  gh-updater 自身的文件夹受到保护
- 所有列表都支持滚动（十字键长按连发、摇杆、滚动条、位置
  指示）。长名称只在选中行横向滚动（跑马灯），可以读到末尾
- 内置预设**只包含无法通过 brewstore 安装的工具**
  （nx2-flow / S2-Loader / SeedSwap / HEN Switcher）。
  brewstore 上有的请从那里安装。通过搜索或 URL 自行添加的
  工具没有任何限制

## 语言设置

在主屏幕的“Language”中选择日语或 English。上下移动会即时
预览，A 确认，B 还原。选择会记录在 `tools.txt` 的
`# gh-updater: lang=<ja|en>` 行中，下次启动时生效。没有 lang
行时由主机语言决定（日语主机为日语，其他为英语）。显式设置
始终优先。

## 安装

1. 从发布中下载 `gh-updater.nro`，复制到 SD 卡的 `/switch/`
2. 启动 kaiHEN，从 hbmenu 打开 gh-updater
3. 首次启动时会自动创建工具列表
   `/switch/gh-updater/tools.txt`

## 前提条件（网络连接）

将主机连接 Wi-Fi 之前，请先设置 90DNS。

- 首选 DNS：`163.172.141.219`
- 备用 DNS：`207.246.121.77`（面向亚洲・大洋洲）
- 禁用 IPv6，或在两个 IPv6 DNS 栏中都填入 `::` 将其封堵

连接目标只有 github.com / api.github.com 和 GitHub 的 CDN。
即便如此，将主机联网本身仍有风险（系统更新、封禁）。请自行
承担风险。

## 自我更新

更新候选列表中包含 gh-updater 本身。出厂时已预设官方仓库
Garnet0115/gh-updater，无需额外设置即可直接自我更新。

`tools.txt` 中从一开始就包含以下一行：

```
# gh-updater: self_repo=Garnet0115/gh-updater
```

如果你 fork 了本项目、想从自己的仓库更新，请将这一行改写为
自己的 `owner/repo` 并重启 gh-updater（发布中必须包含固定
名称为 `gh-updater.nro` 的附件）。只有当 `self_repo` 为无效值
时，才会显示“自己更新: 要設定”（自我更新：需要设置）且不
下载任何东西。更新流程与普通工具相同，完成后重启
gh-updater 即为新版本。

## 字体

在主屏幕的“Font settings”中选择显示字体（上下移动实时预览，
A 确认；选择保存在 `tools.txt` 的
`# gh-updater: font=<id>` 中）。

内置字体只有 Noto Sans CJK JP（OFL 许可证，许可证文本见
`tools/licenses/`）。收录字符除 ASCII、假名、符号外，还扩展
到 JIS 第一水准汉字（2965 字），因此 GitHub 仓库说明之类的
外部文本中的汉字也几乎都能显示。

- `noto` — Noto Sans CJK JP（标准・内置）
- `custom` — 自己的字体文件（见下文）

v1.0.3 之前内置的 M PLUS 1p / BIZ UDPGothic /
Zen Maru Gothic，为避免字符集扩展带来的体积增加，已在
v1.0.4 中移除。如果 `tools.txt` 中残留旧字体名，会自动回退
到 Noto。想使用 UDP 等字体时，请将该字体文件作为自定义字体
放置。

自定义字体（`custom`）：将自己的字体文件放在
`sdmc:/switch/gh-updater/font.ttf`（`font.otf` / `font.ttc`
也可以，TTC 使用第一个字体面），即可选择。运行时使用
stb_truetype 生成绘制数据。文件不存在或损坏时会回退到 Noto。

Hiragino、Meiryo UI 等商业字体因无法内置或再分发而未包含。
想使用 BIZ UDPGothic、Hiragino、Meiryo UI 等字体时，请将
自己的副本放在上述位置（仅限个人使用）。

文字以 UI 实际使用的尺寸（24/28/32/36/42/46px）精确烘焙，
因此没有缩放模糊。

## 备份管理

在主屏幕的“Backup manager”中，可以列出
`/switch/gh-updater-backup/` 下（包括旧 nx2-flow 备份位置
`/switch/nx2-flow-updater-backup/`）的全部备份，显示工具名、
日期时间和大小。按 Y（或 A）可在确认路径和大小后删除一条。

按 X 可将每个工具的保留上限在无限制（默认值）→ 3 → 5 → 10
之间切换。**每个工具的最新备份不受上限影响**，上限只作用于
更旧的备份（上限为 3 时，保留最新备份加最多 3 个旧备份）。
降低上限时，会在确认将删除的数量后删除旧备份。更新成功后
也会立即执行同样的清理（该次更新创建或依赖的备份不参与
清理）。设置记录在 `tools.txt` 的
`# gh-updater: backup_cap=<0|3|5|10>` 行中。删除严格限定于
上述两个备份位置正下方的备份文件夹。工具详情界面的 Y 按钮
（恢复到最近的备份）与以往相同。

## 文件管理

在主屏幕的“File manager”中可以浏览 SD 卡（`sdmc:/`）。
文件夹优先、按名称排序，显示大小、日期时间和剩余空间。
A 打开文件夹（在文件上则打开操作菜单），X 打开操作菜单
（重命名／复制／移动／删除），Y 新建文件夹，B 返回上一级。
复制和移动需选择目标文件夹，带有进度显示、剩余空间检查和
覆盖确认。重命名和新建文件夹使用系统键盘（无法打开时使用
内置键盘）输入。

**保护**（默认：开启）：当前环境 `/kaihen`、`hbmenu.nro` 和
gh-updater 自身的文件夹 `/switch/gh-updater` 不能删除、移动
或重命名，也不能作为复制目标（从受保护位置复制出来是
可以的）。按 − 按钮可切换保护。关闭保护时，以及在关闭状态
下操作受保护目标时，都会出现明确写出路径的强确认。设置
记录在 `tools.txt` 的 `# gh-updater: filer_protect=<on|off>`
行中。`/switch` 下等其他与自制应用相关的位置，在操作前也
会出现警告确认。路径被限定在 `sdmc:/` 内部，`..` 等会被
拒绝。

另外，更新工具本体的安装处理不会写入 `kaihen/` 或
`nx2-flow/compat/`，这一安全设计与以往相同。文件管理只执行
你在屏幕上明确选择的操作。

## 安全设计

- 下载会先完整落到临时文件并验证（HTTP 200、大小一致、zip
  能打开且包含必需文件、.nro 的 NRO0 魔数），然后才解压。
  中途失败时，当前环境保持原样
- 覆盖前会将当前程序文件暂存到
  `/switch/gh-updater-backup/<tool>/<version>/`；备份失败时
  安装本身也会中止。按 Y 按钮可恢复到最近的备份
- zip 解压只在每个工具允许的文件夹前缀内部进行。`kaihen/`
  下、`nx2-flow/compat/` 下、绝对路径、包含 `..` 的路径，
  无论配置怎么写都始终拒绝
- 每个文件先以临时名写入，核对大小后再 rename。只删除自己
  的临时文件
- TLS 使用主机的 ssl 服务（系统信任库），验证 CA、主机名和
  日期
- 稳定版检查基本不使用 GitHub API（releases/latest 重定向
  ＋附件 URL 拼接）。只有预发布版和搜索使用 API
- 日志追加写入 `/switch/gh-updater.log`

## 添加工具

通过搜索、URL 或书签添加最简单。手动添加时，在
`/switch/gh-updater/tools.txt` 中加入 `[tool]` 块并重启。
格式详情请参阅 tools.txt 开头的注释和分发版 README。

## 构建

需要 devkitPro + ounce-devkit（面向 Switch 2）。

```sh
export DEVKITPRO=/opt/devkitpro
make
```

开发时使用的配置：

- devkitA64 r29.2、switch-tools、switch-zlib（内置 minizip）
- libounce 20261127 / libkaihen 20261201.1（ouncebrew 官方包）

重新生成字体图集（通常不需要；`source/font_data.h` 已预先
生成并内置）：

```sh
python3 tools/make_font.py
```

主机端测试（配置解析、发布解析、安全判定等）：

```sh
cd tests && cc -I../source -o host_test host_test.c && ./host_test
```

## 历史

v1.0.0 是首个公开版（最新为 v1.0.5）。此前的开发版
（2026-12-15〜16）作为 beta 版保留在
[CHANGELOG.md](CHANGELOG.md) 中。

## 致谢

- ouncebrew（kaiHEN / libounce / ounce-devkit）
- 内置字体：Noto Sans CJK JP（SIL Open Font License 1.1，
  见 `tools/licenses/`）
- stb_truetype（Sean Barrett，公有领域/MIT）
- 更新对象工具的各位作者（nx2-flow、S2-Loader、SeedSwap、
  HEN Switcher 等）

## 关于作者

我住在日本，自称点子大王。我觉得自己有好奇心和想象力，但完全不会编程，所以那方面就交给可靠的搭档了。向全世界的先驱者致敬。另外，大家的意见和在意的边缘情况，请尽管多多联系我。

## 许可证

GPL-3.0-or-later（[LICENSE](LICENSE)）。
