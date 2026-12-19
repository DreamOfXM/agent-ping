# Agent Ping

![许可证](https://img.shields.io/badge/license-Apache--2.0-blue.svg)
![平台](https://img.shields.io/badge/platforms-macOS%20%7C%20Linux-lightgrey.svg)
![界面语言](https://img.shields.io/badge/UI-zh%20·%20en%20·%20de%20·%20it%20·%20ja%20·%20ko-lightgrey.svg)
![版本](https://img.shields.io/github/v/release/DreamOfXM/agent-ping?label=release&color=blue)

[English](README.md) · [产品页](https://dreamofxm.github.io/agent-ping/)

[安装](#安装) · [用法](#用法) · [隐私](#隐私) · [限制](#限制)

好几个 agent 工具同时在跑，谁完成了、谁在等你授权，容易漏看。Agent Ping 读这些工具本来就会写的本地日志，把要你动手的那几条放到屏幕右缘，双击就回到那条会话。

[![右缘窄柱：左边是屏幕上常驻的窄条，右边是指针移到边缘时立即展开的预览卡（点图看原图）](docs/fig-04-edge-zh.png)](docs/fig-04-edge-zh.png)

## 安装

macOS 13 及以上装预编译版；带 X11 的 Linux 只能从源码构建；Windows 暂不支持。

```sh
brew tap DreamOfXM/agent-ping https://github.com/DreamOfXM/agent-ping
brew trust dreamofxm/agent-ping          # 第三方 tap，只需要跑一次
brew install --cask agent-ping
```

包里自带 glfw 和 freetype，不用先装依赖。安装包用 Developer ID 签名、经 Apple 公证，正常安装不会弹「无法验证开发者」；真弹了别放行，来 [Issues](https://github.com/DreamOfXM/agent-ping/issues) 说一声。

想自己编一份、或者 26 MB 下不动，用同一个 tap 里的 formula 本地编译；它需要 Xcode 命令行工具，Apple 芯片上约一分钟：

```sh
brew tap DreamOfXM/agent-ping https://github.com/DreamOfXM/agent-ping
brew trust dreamofxm/agent-ping
brew install agent-ping && agent-ping
```

<details>
<summary>brew 停在 Homebrew 的 Xcode 准入检查</summary>

`Error: Xcode alone is not sufficient…` 是 Homebrew 对源码构建的要求，不是本项目的；Command Line Tools 太旧，就去系统设置 → 软件更新里更新它。嫌麻烦就直接用上面的 cask，全程不碰编译器。

</details>

升级与卸载按安装时走的那条路：

```sh
# 先更新 tap
brew update

# cask 装的
brew upgrade --cask agent-ping

# formula 装的
brew upgrade agent-ping
```

```sh
# cask 装的
brew uninstall --cask agent-ping

# formula 装的
brew uninstall agent-ping && brew untap DreamOfXM/agent-ping
```

两种都装过会出两个菜单栏图标——留一个就好。

## 用法

今天想知道「谁在等」，得来回切窗口、看每个终端的最后一行。这里改成屏幕边上一份清单，双击就回到那条会话。

- **只在菜单栏。** 装完从启动台打开一次：它没有 Dock 图标，也没有能切回来的窗口，只在菜单栏右端、时钟旁边留一颗「椭圆里一颗星」。第一次启动会自己打开面板。
- **总览屏**把等你授权、等你回答、出错结束的会话排成队列。双击一行，跳回那条会话。
- **用量与额度屏**和**权益屏**看各家的余额、今日用量，以及各家自己记的领取状态。会话列表里每一行的 tokens／Credits 前面都写着「已用」，剩下的额度另画成右侧胶囊：Antigravity 行给已用 tokens，WorkBuddy 行给已用 tokens 与积分余额。同一账户的 5 小时窗与周窗分色：5 小时是冷蓝、周是紫，标签和进度条同色，两格数字不会看着像同一个数。
- **两个 Google 桌面 App。** 装了 Gemini 桌面 App 或 Antigravity，它们各占一路来源：在跑／在等按会话逐行进队列，点一行跳进那条会话，额度进「用量与额度」屏。Antigravity 把同一份额度按它自己的模型目录归成一行（展开能逐条核对原始报数），并给出它自己记的已用 tokens；Gemini 的数字来自它自己「设置 → 用量限额」页上的 5 小时窗、周窗和 AI 点数（经辅助功能读页面文字，见[隐私](#隐私)），另有日志里的「哪几个模式触了上限」。读不到就写未知，不拿 token 用量推算。
- **右缘窄柱。** 面板收起后，屏幕右缘留一根 44pt 窄柱：谁在等、谁刚完成，不切窗口就知道。
- **提醒**按会话去重，只发一次。横幅发不出去改用声音。「免打扰」只暂停发送。
- **界面**内置中／英／德／意／日／韩六种语言，设置屏直接切换。

[![01 · 一屏看清谁在等你：左边总览，右边会话详情，圈里的编号对应图例（点图看原图）](docs/fig-01-queue-zh.png)](docs/fig-01-queue-zh.png)

*本文图片由程序自己用演示数据渲染；「样例数据」标签是产品自己的。*

**数字哪来的？** 每个数字都读自各家工具在本机自己给出的读数——日志、它自己开的本地端口，或它自己界面上显示的文字（Gemini 的用量页，经辅助功能读）——不走账单接口、不换算成金额，它没给的那一格就空着。逐屏导览和每个数字的完整定义在[产品页](https://dreamofxm.github.io/agent-ping/)。

**想看到问题的原文和选项？** 光读日志不够，要接 hook：Claude Code 和 Qoder CLI 在面板的**接线**屏点一下按钮就接上了。hook 只把问题抄进本地收件箱，从不替你回答。

## 隐私

[![03 · 每个来源、连它们扫出了什么都摊开：左边全部工具，右边今日完成（点图看原图）](docs/fig-03-sources-zh.png)](docs/fig-03-sources-zh.png)

没有服务端、没有账号、没有埋点。下面每一条都读你自己工具本来就有的东西，会话正文一律不外发。只有四处例外，都是「那个工具自己不把状态写盘」逼出来的：

- **Antigravity** — 面板改向它自己在 `127.0.0.1` 上开的那个本地端口发请求：端口号与它自己写的本地令牌取自 `~/.gemini/antigravity/daemon/hub_*`，每次请求还核对「监听这个端口的进程仍是 hub 记下的那个 pid」，别的地址一律连不上。令牌只在内存里，不落盘、不外发。
- **ZCode** — 它的 5 小时／周两窗只在 ZCode 自己的额度接口里。面板先从登录钥匙串取条目「ZCode Credential Encryption」的密钥，解开 `credentials.json` 里那把 api-key，再向 `https://open.bigmodel.cn/api/monitor/usage/quota/limit` 发一次只读 GET。那是元数据接口，不触发模型、不耗额度；发出去的只有那把 api-key（`Authorization` 头），请求里没有会话正文、文件路径或机器名，结果在本机缓存 120 秒。钥匙串读不到（比如在 SSH 会话里跑）就整格空着，卡面如实写未知。
- **Gemini 桌面 App** — 它的 5 小时窗、周窗与剩余 AI 点数只画在自己的设置界面里。面板约每 5 分钟用 macOS 辅助功能临时打开它的「设置 → 用量限额」页，只读这一页上的文字（百分比、重置时间、剩余点数、更新时间），读完关掉自己开的设置窗；它在前台时不抢焦点，等你切走再读。不截屏、不读聊天正文、不读账号凭据；读到的文字只在内存里解析。系统设置里没给「辅助功能」授权时这一步跳过，数字保持未知。
- **WorkBuddy** — 它的套餐与积分余额只画在自己的账号头像菜单里。面板至多每 5 分钟用 macOS 辅助功能按开一次那个菜单（它在前台，或你 5 秒内敲过键、按过鼠标、滚过轮时都不按；鼠标自己抖不算操作），只读「套餐」「积分余额」两格文字与数字，随即按回合上并把焦点还回去。不截屏、不读聊天正文、不读账号凭据；读到的文字只在内存里解析。没给「辅助功能」授权时这一步跳过，余额保持未知或沿用上次的缓存。

网络请求只在 ZCode 那一条上发生；Antigravity 只连自己的 `127.0.0.1`，Gemini 和 WorkBuddy 那两步不出本机。

- **Qoder CLI** — `~/.qoder/projects/**/*.jsonl`：会话、标题、工作目录、时间、token 与 Credits 用量、轮数
- **Claude Code** — `~/.claude/projects/**/*.jsonl`：同上，不记 Credits
- **Codex** — `~/.codex/sessions/**`：会话、工作目录、token 用量、结果、额度读数
- **ZCode** — `~/.zcode/cli/db/db.sqlite`：会话、每条的最后一句、token 用量、子代理记录，还有没回完的那条「等你回答」（只读）。它的 5 小时／周两窗不写进这个库，见上面第二条例外
- **WorkBuddy** — `~/.workbuddy/workbuddy.db`、`~/.workbuddy/projects`：会话、token 用量；套餐与积分余额取自它自己的账号菜单（见上面第四条例外）
- **OpenCode** — `~/.local/share/opencode/opencode.db`（认 `$XDG_DATA_HOME`）：标题、工作目录、更新时间、token 用量、工具状态（只读）
- **Gemini 桌面 App** — `~/Library/Caches/com.google.GeminiMacOS/Logs`：它自己记的任务开始／计划／结束／触及上限，用来判「在跑」还是「在等」；只读这些事件行，不读聊天正文。5 小时窗、周窗与剩余 AI 点数取自它自己的「设置 → 用量限额」页（见上面第三条例外）。逐会话行另取自 `~/Library/Caches/com.google.GeminiMacOS/Gemini/<账号>/ChatInfo2.store`（只读打开、`PRAGMA query_only=1`），只取明文的会话 id、最近活动时间、消息数和「其中几轮是你发的」；标题和正文都在 `ZENCRYPTEDPROTOBYTES` 那一列的密文里，那一列一字节都不读，也不碰它的钥匙串
- **Antigravity** — `~/.gemini/antigravity/daemon/hub_*` 加它自己的本地端口：任务的状态、工作目录、摘要与时间，还有端点自己报的每一格额度——逐条模型配置的 5 小时剩余比例与重置时刻，加上只有汇总接口才给的周窗。额度按「池 × 时间窗」一行一格，5 小时那行展开能逐条核对原始报数；周行展开给的是端点在这一组里自己列出的成员模型（这一窗它只给整池一个比例，不逐条报数）。Gemini 那一池与第三方那一池的数字不会并成一处。已用 tokens 来自同端口逐步的 `modelUsage`，只取 inputTokens／outputTokens／cacheReadTokens 三个数字（按 messageId 去重），响应里的其余内容不保留
- **权益领取** — `~/.workbuddy/logs/main.log`、`~/Library/Application Support/com.qoder.app.stable/logs/*/main.log`、`~/.zcode/v2/logs/<日期>.log`：各家自己记的签到结果、可领状态、面值与作废时间
- **账户余额** — `~/.codex/sessions/**`、`~/Library/Application Support/com.qoder.app.stable/logs/*/main.log`、`~/.zcode/v2/logs/<日期>.log`：各家记的「还剩多少／一共多少」，和写下时间
- **Hook 收件箱** — `~/Library/Application Support/AgentPing/hooks/*.json`：等你回答的问题原文与选项。只有装过 hook 才有内容

Linux 上 Agent Ping 自己的路径在 `$XDG_CONFIG_HOME` 和 `$XDG_DATA_HOME` 下，没设就用 `~/.config` 和 `~/.local/share`。

它**不读**浏览器 cookie、shell 历史、账号登录态，也不读上面没列的内容。挨着「凭据」二字的只有 Antigravity 和 ZCode 这两条例外：Antigravity 写在 `hub_*` 里的本地令牌只拿来给它自己的 `127.0.0.1` 端口做请求头，不写进任何文件；ZCode 那把 api-key 只用来给它自己的额度接口做鉴权，取密钥时会读登录钥匙串里「ZCode Credential Encryption」这一条（`security find-generic-password -s … -w`），不碰其他条目——macOS 第一次放行前会照例弹一次钥匙串授权，拒了就当读不到，两窗空着。Gemini 那条只用辅助功能读用量页上的文字、WorkBuddy 那条只读它账号菜单上的「套餐」「积分余额」两格文字，都不碰登录态和凭据；Gemini 的会话行只从它本地库里取明文的 id 与时间，加密列不读也不解。

它会写的只有：状态目录里的几个记录文件（提醒去重、设置、未读标记）和 WorkBuddy 积分缓存 `wb-points.txt`（只在读不到菜单时垫底）；装 hook 时的 `hook.sh` 和两份 CLI 配置（改前先逐字节备份）；开着「登录时启动」时的登录项；Linux 通知失败时的一个临时日志。

会话标题会显示在屏幕上，提醒里也有原文——截图分享时注意这一点。

## 限制

提 issue 之前先读这段，每条都写了原因：

- **macOS 横幅可能被系统拒发。** 去系统设置 → 通知里放行。之前面板改用声音。
- **跳进 ZCode 会话是绕路，不是接口。** 靠敲它自己的 ⌘K 检索，需要辅助功能授权。没授权只能唤起 App。
- **未读点不与工具联动。** 它的含义是「没通过本面板打开过」。
- **权益卡只能事后确认。** 没领的那一期不在本机日志里，所以没有预告；读数只在各家写盘时才变。
- **Linux 的提醒和出声还年轻。** 只在容器里验过，没上过真桌面和真硬件。缺依赖时退化成没有托盘图标的普通窗口。
- **Linux 点横幅不跳会话。** 只能唤起 App，或打开会话的工作目录。
- **只有十一个来源，不是「所有 agent」。** Qoder CLI、Claude Code、Codex、ZCode、WorkBuddy、OpenCode、Pi、千问办公、DeepSeek Harness，加上 Gemini 桌面 App 与 Antigravity。ZCode / WorkBuddy / OpenCode 要带 SQLite3 的构建，DeepSeek Harness 要带 zstd 的构建，后两个只在 macOS 上采。
- **Gemini 桌面 App 的数值要经辅助功能读设置页。** 5 小时窗、周窗与剩余 AI 点数取自它自己的「设置 → 用量限额」页；系统设置里没给 Agent Ping「辅助功能」授权时读不到，数字写未知（日志里的「哪几个模式触了上限」照常显示）。App 在前台时面板不抢它的窗口，等你切走再读；约每 5 分钟刷新一次。那个页面自己会滞后，写着「更新于 N 分钟前」时按旧快照标注；AI 点数只有剩余数、没有总点数就不画分母。
- **Gemini 桌面 App 的会话行写的是 id 尾号，不是会话标题。** 标题和正文存在它本地库的加密列 `ZENCRYPTEDPROTOBYTES` 里，密钥在 Gemini 自己的私有钥匙串组。面板不解密、不弹钥匙串授权，所以行上给的是 `Gemini 2d7dc033` 这样的会话 id 尾号（`ZCHATUUID` 去掉 `c_` 后的前 8 位）：同一台机器上几条会话靠它对上号，但看不出各自在聊什么。点一行还是能跳到那条会话——走它自己的深链，实测认的就是库里那个原样 id。
- **Gemini 桌面 App 不显示已用 tokens。** 它本机不写逐会话的 token 用量，面板不拿额度读数反推，那一格保持未知；Antigravity 与 WorkBuddy 的已用 tokens 来自各自本机的读数。
- **WorkBuddy 的积分余额要经辅助功能读账号菜单。** 面板至多每 5 分钟（你空闲且它不在前台时）短暂按开一次它自己的账号菜单，读「套餐」「积分余额」后立刻合上并还回焦点；没给「辅助功能」授权或菜单被别的弹窗占着时读不到，余额沿用上次缓存的读数。
- **没有真背景模糊；深底菜单栏上托盘图标不太显眼。** 玻璃质感是手画的，改图标意味着重画已定稿的标识。
- **搜索框键盘焦点未实测。** ⌘/Ctrl+F 和 Esc 已接上；打字没过滤效果的话，请报 issue。
- **设置、接线、授权三屏还是旧版面。** 其余屏已重做，这三屏会跟上。
- **资源重置卡不实现。** 本地日志没有这项，就不显示。
- **只开一个工具、一个窗口。** 如果你从不在几个 agent 之间来回切，这个面板基本只是把眼前的东西又摆一遍。

## 构建

硬要求：C++17、CMake ≥ 3.20、Ninja、GLFW3、FreeType 2、OpenGL 3.3 core，macOS 13+ 或带 X11 的 Linux。

可选依赖缺了会怎样，CMake 都会明说：SQLite3 缺了，跳过 ZCode、WorkBuddy、OpenCode 三路；zstd 缺了，DeepSeek Harness 那一路不接入；Linux 上 libdbus-1 缺了没有托盘图标，libx11 + libxext 缺了窄柱关着。命令都在仓库根目录跑。

macOS（产出 `build/AgentPing-cpp.app`）：

```sh
brew install cmake ninja glfw freetype zstd
cmake -S . -B build -G Ninja && cmake --build build
sh Tools/make_bundle.sh
```

Linux（Debian 12 包名）：

```sh
sudo apt-get install -y cmake ninja-build libglfw3-dev libfreetype6-dev \
    libsqlite3-dev libzstd-dev libgl1-mesa-dev libdbus-1-dev libx11-dev libxext-dev
cmake -S . -B build-linux -G Ninja && cmake --build build-linux
# 提醒层要真行为还需两个包：libnotify-bin（横幅）、sound-theme-freedesktop（出声）
```

每次推 main，CI 都在 Debian 12 容器里把上面那条 apt 命令原样跑一遍，再构建、量窄柱的点击穿透。包列表就是从这份 README 里读的，失效会报错，不会悄悄过期。

装进应用菜单：

```sh
sudo cmake --install build-linux            # 前缀默认 /usr/local
```

菜单里找不到，就加 `--prefix /usr` 重装。

## 文档

- [产品页](https://dreamofxm.github.io/agent-ping/) —— 功能导览、同类对比、常见疑问在那边。它的「隐私」链接回到的是这一节。
- [Issues](https://github.com/DreamOfXM/agent-ping/issues) —— 报 bug、许愿新工具，中英文都行。先读[限制](#限制)。

## 许可

Apache License 2.0 — 见 [LICENSE](LICENSE)。

第三方材料保留各自条款：Dear ImGui 是 MIT（`vendor/imgui/LICENSE.txt`），界面字体是 SIL OFL 1.1（`fonts/LICENSE-*.txt`）。Noto CJK 带保留字体名 `Source`：可以改，但改完不得沿用那个名字。
