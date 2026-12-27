# PhiSave · Phigros 存档工坊

> 一个可以读写 Phigros 云存档**全部字段**的本地工具：剧情进度、成绩、货币、解锁位、设置、玩家资料都能改。
> 纯 Python 标准库实现，零第三方依赖；界面跑在本机浏览器里，存档不经过任何服务器。

![总览](docs/screenshot-overview.png)

---

## 一、先看仓库：Phigros-C89-Controller 是怎么改存档的

### 1. 仓库里其实没有代码

[PhigrosLabs/Phigros-C89-Controller](https://github.com/PhigrosLabs/Phigros-C89-Controller) 的公开仓库只有两个文件：

```
README.md                    功能说明、下载、使用指南
docs/build-and-release.md    构建与发布流程（Flutter 3.44.1 / Dart 3.12.1）
```

外加 Releases 里的 Android / Windows / Linux / macOS / iOS 产物。
README 明确写着「采用双仓库隔离管理」：**协议实现、数据结构、密码凭据都在私有仓库**，公开仓库只放文档与发行版。

所以想「看懂它怎么改存档」，只能从它依赖的两端入手：

- 它改的是什么文件 —— 社区早已公开的 `game_record.dat` 格式；
- 它和服务器怎么交互 —— TapTap（LeanCloud）的 `_GameSave` / `_File` 接口。

### 2. 它做的一件事：改 `gameProgress` 里的几个位

云存档 `game_record.dat` 是一个 ZIP，里面有 5 个条目，每个条目是「1 字节版本号 + AES-256-CBC 密文」：

| 条目 | 内容 | 版本 |
| --- | --- | --- |
| `gameProgress` | 主线进度、货币、各类解锁位 | 1 ~ 6 |
| `gameRecord` | 全曲成绩（分数 / ACC / FC） | 1 |
| `gameKey` | 收藏品、单曲、曲绘、头像解锁 | 1 ~ 3 |
| `settings` | 音量、延迟、按键缩放等 | 1 |
| `user` | 签名、头像、背景 | 1 |

这个仓库没有公开源码，所以下面列的不是它的代码，而是**存档里与它功能一一对应的字段**（来自社区公开格式）。C89 控制器只碰 `gameProgress` 里的第八章 / 第九章部分，完全不碰成绩，这也是它敢说「不影响 RKS」的原因：

```text
// 第八章
chapter8UnlockBegin          入场
chapter8UnlockSecondPhase    第二阶段
chapter8Passed               通关
chapter8SongUnlocked         6 首曲目的位掩码

// 第九章表层（4.0.0 起）
chapter9UnlockBegin
chapter9SongUnlocked
chapter9SecretChallengeLifeTier / SelectedLifeTier   一个字节拆两个 4 位
chapter9SecretPassword

// 第九章里层（4.0.1 起）
chapter9Phase2SongUnlocked
chapter9Phase2Begin / Passed / c9BaselineChallengeReached
chapter9Phase2Step
```

因为这些都是**定长字段**（bool 挤在同一个字节里，位掩码就是一个 u8），改完不用重排文件，只需要把整个 ZIP 重新加密打包即可。

### 3. 完整链路

```
TapTap OAuth 授权
   └─ 拿到 sessionToken（相当于账号凭证）
        └─ GET  /1.1/users/me                       拿 objectId / 昵称
        └─ GET  /1.1/classes/_GameSave?where=…      拿 summary + gameFile.url + MD5
        └─ GET  gameFile.url                        下载 ZIP，本地校验 MD5
             └─ 解 ZIP → 逐条 AES 解密 → 解析二进制
                  └─ 改 gameProgress 的位 → 重新序列化 → 重新加密 → 重新打包
        └─ 上传新文件（fileTokens 分片上传 + fileCallback）
        └─ PUT  /1.1/classes/_GameSave/{id}         更新 gameFile 指针与 summary
   └─ 游戏内「同步云存档」→ 拉到新进度
```

### 4. 它自己加的三条「合法性」约束

README 里写得很清楚，本质都是**防止生成游戏不认的存档**：

1. **单向依赖**：第八章没通关时不允许写第九章进度；回退第八章会联动清空第九章。
2. **回退重置非布尔量**：倒退阶段时把生命档位、密码这类值一起归零，避免「进度退了但档位还在」。
3. **密码不内置**：隐藏曲密码必须玩家在游戏内解出来自己填，工具不预设、不泄露；一旦回退并同步，内存里的密码立刻销毁。

这三点我在自己的工具里照做了（见下文「一致性检查」）。

### 5. 这套格式为什么能被第三方读

因为**加密密钥硬编码在客户端里**，所有玩家共用同一组 AES-256 密钥与 IV，它只起到「防止手改」的作用，不是安全边界。
社区从 2022 年起就有多个开源实现能完整解析，格式本身早已不是秘密：

- [PhigrosLibrary](https://github.com/7aGiven/PhigrosLibrary)（C）
- [Phi-CloudAction-python](https://github.com/wms26/Phi-CloudAction-python)（Python，补全到 v5/v6）
- [Phigrsaves](https://github.com/Bad0RANG3/Phigrsaves)（TypeScript）
- [PhiStore](https://github.com/html5syt/PhiStore)（C#，含上传协议）

我在实现前把这些实现逐一对照过，并做了双向验证：

- 本工具生成的存档 → 交给 Phigrsaves 的 TypeScript 解析器读取，字段值完全一致；
- 反过来让 Phigrsaves 解析并重新序列化 → 用本工具回读，逐字段比对 **0 差异**。

完整二进制规格见 **[docs/format.md](docs/format.md)**。

---

## 二、这个工具做了什么

C89 控制器只能改第八章 / 第九章的进度。这个工具把范围扩到**整份存档**：

| 页面 | 能改什么 |
| --- | --- |
| **总览** | RKS、课题分、谱面统计、章节完成度、一致性检查、快捷操作 |
| **剧情进度** | 第八章 / 第九章表层 / 第九章里层的每个节点、每首曲目解锁位、生命档位、密码、剧情阶段 |
| **章节解锁** | 全部主线 / 支线章节的开放状态、逐章解锁、一键解锁；精选集折叠展示 |
| **成绩记录** | 曲库全部曲目（未玩过的显示「未游玩」，点「添加」或批量填充自动补记录）任意难度的分数、ACC、FC；勾选批量修改（表头全选 / 半选）、批量填充、全部 Φ、清除；CSV 导入导出（可在 Excel 里改） |
| **货币与解锁** | 5 档 Data 货币、课题分等级、隐藏曲 4 位标记、AT 解锁位、Random 切片、Takumi |
| **收藏与 Key** | 三百多个 Key 的 5 类解锁位与数量（收藏品碎片、单曲、收藏品、曲绘、头像） |
| **游戏设置** | 多押辅助、FC/AP 指示、打击音效、低分辨率、设备名、6 个浮点参数 |
| **玩家资料** | 签名、头像、背景、是否显示 ID |
| **原始数据** | 直接编辑完整 JSON 结构 |
| **改动预览** | 当前存档与打开时的原始文件逐项对比，按分组列出「旧值 → 新值」和 RKS 变化 |

外加：

- **本地优先**：解析、编辑、打包全在本机完成，默认不联网。
- **撤销 / 重做**：`Ctrl+Z` / `Ctrl+Y`，最多 40 步；批量操作、CSV 导入都进撤销栈。在输入框里按 `Ctrl+Z` 仍然是文本撤销。
- **曲库可在线更新**：一键从社区源获取最新定数表（游戏加了新曲不用等新版本），也可手动导入 `songs.csv` 或 phi-plugin 的 `info.csv`。
- **可选的云存档读写**：在「连接云存档」里点「TapTap 登录获取」直接登录 TapTap 账号（或用 `phisave login` / 手动填 sessionToken），登录后自动下载，改完一键上传。
- **上传前回读校验**：上传完成后把文件重新下载回来比对 MD5，不一致就中止，不会把云存档指针切到坏档。
- **一致性检查**：按 C89 控制器同样的规则检查非法组合（八章未通关却有九章进度、生命档位越界、分数超范围……）。
- **章节解锁**：Phigros 没有「章节锁」字段，章节开放由前置曲目的成绩实时判定。工具按官方解锁链补齐必要曲目的 A 级成绩，不会覆盖更好的记录。
- **无损往返**：不认识的字段、不认识的 ZIP 条目、无法解析的条目都会原样保留。

![章节解锁](docs/screenshot-chapters.png)

![剧情进度](docs/screenshot-story.png)

### 还有一份原生版：`c/`

`c/` 是同一套存档格式的 C 语言重写，自带 Win32 原生界面，不依赖 Python、不需要运行库，编译出来是单个约 180 KB 的 `PhiSave.exe`，双击即用。

- 自实现 AES-256-CBC、ZIP 读写、MD5 / SHA1 / HMAC-SHA1、WinHTTP 客户端与 TapTap 设备码登录；
- 9 个视图，外加一个「改动预览」页，把当前存档与打开时的原始字节逐项对比；
- 窗口缩放会按新宽度重排；收藏 Key 的类型位与 flags 可直接改；设置页底部可一键获取最新曲库或手动导入；
- 账号没有云端存档记录时，登录后点上传会自动新建一条（首次不必先在游戏里同步）；
- 已与 Python 版双向验证：5 个条目逐字节往返一致，RKS 计算结果一致。

构建方式与踩坑记录见 [c/README.md](c/README.md)。

### 不想装环境？直接下 Release

[Releases](https://github.com/LTY-lty0712/PhiSaveEditor/releases) 里有这些包，按平台取用：

| 文件 | 说明 |
| --- | --- |
| `PhiSave-<ver>-win64.exe` | **C 版**（Windows），约 180 KB，静态链接，双击即用，不依赖任何运行库 |
| `PhiSave-<ver>-portable.exe` | **Python 版便携包**（Windows），约 8 MB，单文件；双击开独立窗口，带参数则按命令行子命令走 |
| `PhiSave-<ver>-linux-x86_64` | **Linux 单文件**（Python 版），`chmod +x` 后直接运行；`./PhiSave-<ver>-linux-x86_64 gui` 或双击桌面入口 |
| `PhiSave-<ver>-android.apk` | **Android 安装包**（debug 签名，可直接安装到手机/模拟器） |
| `PhiSave-<ver>-ios-unsigned.ipa` | **iOS 未签名包**（完全未签名，用 Sideloadly / AltStore / 爱思助手重签后安装，或用 Xcode 自签） |
| `phisave-<ver>-py3-none-any.whl` | 标准 wheel，`pip install` 后用 `phisave` 命令 |

`SHA256SUMS.txt` 是上面这些的校验和。打 tag（`v1.8.0` 这种）会自动出包，版本号取自 tag 并与 `phisave/_version.py` 校验一致。

> 便携包是 windowed 构建，没有独立控制台。在命令行里带参数运行时会附着到当前控制台；
> 若在资源管理器里双击则直接开界面（用 Edge / Chrome 的 `--app` 模式开独立窗口，关窗即退出；
> 找不到浏览器时退回默认浏览器）。

---

## 三、开始使用

### 环境

只需要 **Python 3.8+**，不需要 `pip install` 任何东西。

- Windows：装 [Python](https://www.python.org/downloads/) 时记得勾选 `Add Python to PATH`
- macOS / Linux：系统自带或 `brew install python`

### 启动

```bash
# Windows
双击 start.bat

# macOS / Linux
./start.sh

# 或者手动
python -m phisave gui            # 用 Edge / Chrome 的独立窗口打开（没有地址栏）
python -m phisave gui --browser  # 强制用系统默认浏览器
```

会在独立窗口里打开界面（找不到 Edge / Chrome 就退回默认浏览器），把 `game_record.dat` 拖进去即可。
窗口关掉后本地服务也会跟着退出。开窗过程会记到 `%USERPROFILE%\.phisave\gui.log`（选了哪个浏览器、
窗口多久出来、有没有回退默认浏览器），如果还是弹出了普通浏览器窗口，先看这个日志。
想先看看界面长什么样，可以直接拖 `samples/demo_game_record.dat`（全部是伪造数据，不会影响任何账号）。

> 服务只监听 `127.0.0.1`，局域网内其它设备访问不到。所有 POST 接口都要求页面内注入的一次性令牌，防止别的网页偷偷调用。

### Linux

三种用法，任选：

```bash
# 1. 直接用源码（需要 Python 3.8+，零依赖）
./start.sh

# 2. 单文件可执行程序（从 Release 下载）
chmod +x PhiSave-1.17.0-linux-x86_64
./PhiSave-1.17.0-linux-x86_64 gui

# 3. 装进应用菜单和 ~/.local/bin（不需要 root）
./packaging/install-linux.sh                    # 装指向本仓库的启动脚本
./packaging/install-linux.sh dist/PhiSave       # 或者装单文件可执行程序
```

装完后在桌面应用菜单里搜 **PhiSave** 就能打开，也可以在终端里直接敲 `phisave`。
Linux 上没有 Edge / Chrome 的 `--app` 窗口时直接走 `xdg-open` 打开默认浏览器；
用 `./start.sh --no-browser` 可以只起服务（比如放到服务器上或自己配反向代理）。

### 移动端（Android / iOS）

移动端用 [BeeWare Toga](https://toga.beeware.org/) 做一个原生窗口，里面放系统 WebView
（Android WebView / iOS WKWebView），加载本机 `http://127.0.0.1:<port>/` 上的同一套编辑器，
核心解析逻辑一行没改。

**手机上的 WebView 不支持选本地文件、也不支持下载保存**，所以移动端界面会自动切换成
云存档模式：隐藏「打开本地文件 / 导出 / 原始备份 / CSV 导入导出」，只保留
**连接云存档 → 输入 sessionToken → 下载 → 编辑 → 上传云端** 这条链路。
（手机上的 WebView 打不开外部授权页，所以「TapTap 登录获取」只在电脑端显示；手机端请先在电脑上登录拿到 token 再填进去。
想先在电脑上看一眼这套界面：`python -m phisave gui --mobile`。）

| 平台 | 怎么装 | 说明 |
| --- | --- | --- |
| **Android** | 下载 `PhiSave-<ver>-android.apk` 直接安装 | debug 签名，可安装到 Android 8+ 真机或模拟器 |
| **iOS** | 下载 `PhiSave-<ver>-ios-unsigned.ipa`，用 Sideloadly / AltStore 重签安装；或用 Xcode 打开工程自签 | 完全未签名（Xcode 26 真机 SDK 不允许 ad-hoc 签名），需要 iOS 17+，真机安装需要自己的 Apple ID 签名 |

自己构建（需要联网，首次会下载 Android SDK / Gradle 依赖，约十几分钟）：

```bash
python -m pip install briefcase toga

# Android（Linux / macOS / Windows 均可）
python tools/sync_mobile.py          # 把 phisave/ 同步到 mobile/src/phisave
briefcase create android
briefcase build android
briefcase package android -p debug-apk
# 产物：build/phisave-mobile/android/gradle/app/build/outputs/apk/debug/app-debug.apk

# iOS（需要 macOS + Xcode 26）
python tools/sync_mobile.py
briefcase create iOS
briefcase build iOS                  # 模拟器版，免签名
briefcase package iOS -i "Apple Development: 你的邮箱"   # 真机 / 上架，需要开发者证书
```

CI 里的未签名 IPA 是在 `briefcase build iOS` 之后直接 `xcodebuild -sdk iphoneos`：
Xcode 26 的真机 SDK 不允许 ad-hoc 签名，所以用 `CODE_SIGNING_ALLOWED=NO` 关掉签名，
并把支持包脚本 `Python.xcframework/build/utils.sh` 里对动态库的 `codesign` 改成空操作；
打出来的 `PhiSave-unsigned.ipa` 里没有任何 `_CodeSignature`，用重签工具签名即可安装。
CI 的 macOS 任务固定跑 `macos-15-intel`（pytest）与 `macos-26-intel`（iOS 构建，带 Xcode 26），
避开公共仓库 arm64 runner 排不到机器的问题。

配置都在 `pyproject.toml` 的 `[tool.briefcase]` 一节：包名 `io.github.lty0712.phisave-mobile`，
Android 打开 `usesCleartextTraffic`（本地服务是 HTTP），ABI 只保留 `arm64-v8a` 与 `x86_64`，
并额外链接 Material Components（Briefcase 模板的 AppTheme 用到了 `colorOnPrimary`）。
CI 里 `.github/workflows/ci.yml` 的 `build-android` / `build-ios` 会自动构建并上传产物。

> **Windows 上构建 Android**：Gradle 不允许项目路径含非 ASCII 字符。仓库放在中文目录下时，
> 在 `build/phisave-mobile/android/gradle/gradle.properties` 末尾加一行
> `android.overridePathCheck=true` 再执行 `briefcase build android`；或者把仓库放到纯英文路径。

### 怎么拿到 `game_record.dat`

三条路，任选：

1. **直接在工具里连云端**：侧栏「连接云存档」→ 点「TapTap 登录获取」自动登录，或手动填 sessionToken → 自动下载并解析。
2. **命令行下载**：`python -m phisave fetch --login -o game_record.dat`（先登录 TapTap 再下载；也可用 `--token "r:xxxx"`）
3. **从设备里取**：Android 需要 root 或备份权限，路径在游戏私有目录下，不如前两种方便。

sessionToken 的获取方式见 [phi-plugin 文档](https://mivik.moe/pgr-bot-help/) 或 [Phi-GetSession](https://github.com/wms26/Phi-GetSession-python)。

### 怎么拿 sessionToken

`sessionToken` 是游戏用 TapTap 账号登录后，TapTap 服务器发给游戏的凭证，形如 `r:xxxxx`。它存在游戏的沙盒里：

- **Android**：`/sdcard/Android/data/com.PigeonGames.Phigros/files/.userdata`，用 MT 管理器或 `adb pull` 取出来，里面 `"sessionToken"` 字段就是。
- **iOS**：沙盒不能直接读，用下面两种方式之一。

**最省事：让工具自己登录。** 图形界面里打开「连接云存档」→ 点 **TapTap 登录获取**，会显示授权码并自动打开浏览器；在浏览器里登录 TapTap 账号并确认后，工具会自动填好 sessionToken 并下载云存档。命令行等价操作：

```bash
python -m phisave login                 # 只取 sessionToken（国服；国际服加 --intl）
python -m phisave fetch --login -o game_record.dat
python -m phisave upload game_record.dat --login
```

登录走 TapTap 官方的 OAuth 设备码流程，凭证只在本机和 TapTap 官方域名之间传递，`sessionToken` 不会落盘。

也可以手动获取（下面两个脚本都不需要第三方工具）：

| 场景 | 命令 | 说明 |
|---|---|---|
| 任意平台，PC + 浏览器 | `tools\get-token-web.bat` | 同上的设备码授权独立脚本。给出授权码并打开浏览器，登录确认后换出 token 并写入 `sessionToken.txt`。 |
| iPhone / iPad + iTunes 备份 | `tools\get-token-ios.bat` | 从**不加密**的本地备份里提取 `.userdata`。加密备份读不了。 |

浏览器授权走的是 TapTap 官方的 OAuth 设备码流程（和电视上「手机扫码登录」同一套），凭证只在你本机和 TapTap 官方域名之间传递，不经过任何第三方服务器。

> 注意：TapTap **网页版**登录后的 cookie / localStorage 里**没有**这个 token —— 网页会话和游戏用的 LeanCloud 凭证是两套东西，F12 里翻不到。必须走上面的设备码流程。
>
> token 等于你的账号，别公开。泄漏了就到游戏里退出登录再重登，旧 token 即刻失效。
> 国际服加 `--intl` 参数：`python tools/get_token_web.py --intl` / `python -m phisave login --intl`

### 改完怎么生效

- 如果是从云端拉取的：改完点「上传云端」→ 游戏内「同步云存档」。
- 如果是本地文件：导出后用你习惯的方式放回去，再让游戏同步。

> **先备份。** 工具顶部有「原始备份」按钮，会把载入时的原始字节原样下载一份。上传前也建议点一次。

---

## 四、命令行

```bash
# 概要
python -m phisave info game_record.dat

# 导出 / 应用 JSON
python -m phisave dump  game_record.dat -o save.json
python -m phisave apply game_record.dat save.json -o new.dat

# 按路径改单个字段
python -m phisave set game_record.dat gameProgress.money.4=999 gameProgress.chapter9Phase2Step=4

# 批量解锁
python -m phisave unlock game_record.dat --chapter8 --chapter9 --chapter9p2
python -m phisave unlock game_record.dat --keys songs,illustration,avatar

# 云端（登录 TapTap 拿 sessionToken；也可以手动 --token "r:xxxx"）
python -m phisave login
python -m phisave fetch  --login -o game_record.dat
python -m phisave upload game_record.dat --login
python -m phisave fetch  --token "r:xxxx" -o game_record.dat
python -m phisave upload game_record.dat --token "r:xxxx"

# 曲库（定数表）
python -m phisave meta status
python -m phisave meta update            # 自动从社区源获取最新曲库
python -m phisave meta update --url https://example.com/songs.csv
python -m phisave meta update --url ./本地曲库.csv
python -m phisave meta reset
```

路径语法就是 JSON 路径：`gameProgress.money.4`、`gameRecord.records[12].levels.IN.score`、`gameKey.keyList[3].type.1`。

---

## 五、实现要点

```
phisave/
├── aes.py        纯 Python 的 AES-256-CBC（有 cryptography / pycryptodome 时自动优先用）
├── codec.py      位打包布尔、varshort、string 等原语
├── model.py      5 个条目的结构定义 + ZIP 封装 + 一致性检查
├── meta.py       曲目定数表与 RKS 计算（优先用导入的缓存，其次内置表）
├── metaupdate.py 曲库在线更新：自动获取最新 / 下载 / 校验 / 缓存 / 回退
├── cloud.py      LeanCloud 读写 + summary 重建 + 上传回读校验
├── taptap.py     TapTap 账号登录（设备码流程）→ 换 sessionToken
├── server.py     本地 HTTP 服务（127.0.0.1）
└── cli.py        命令行
    web/          界面（原生 JS，无构建步骤），随包分发
    data/         songs.csv 332 首曲目（4.2.0 名称与定数）+ chapters.json 章节映射
                  songs.csv 可用 `phisave meta update` 换掉，缓存到 ~/.phisave/songs.csv
c/                C 语言重写 + Win32 原生界面（见 c/README.md）
samples/          一份伪造的演示存档，可以直接拖进界面体验
tests/            pytest 用例（离线运行，不碰真实存档）
docs/format.md    完整二进制规格
```

几个刻意的设计：

- **不猜版本**：遇到比已知更高的 `gameProgress` 版本（比如将来的 v7），用 v6 结构解析，剩余字节进 `_extra` 并在写回时追加。这样游戏更新后工具不会立刻把存档写坏，只是新字段改不了。
- **长度一律重算**：成绩条目和 Key 条目的长度前缀都按实际内容重新计算，不复制原值。
- **上传即校验**：`cloud.upload()` 在切换 `_GameSave` 指针之前，会 GET 一遍新文件并比对 MD5；失败直接抛错。
- **降级不报错**：没有 `cryptography` 也能跑，只是慢一点（纯 Python AES）。

自检：

```bash
python -m phisave.selftest
# 自检通过：格式解析 / 重建 / 修改 全部一致
```

自检覆盖 v1~v6 的 `gameProgress`、v1~v3 的 `gameKey`、完整 ZIP 往返、字段修改后重解析，以及位打包的对齐边界。

完整测试（需要 pytest，全程离线）：

```bash
python -m pip install pytest
python -m pytest
```

`tests/` 里有 191 条用例，覆盖编解码原语、各版本 schema、无损往返、未知版本兜底、一致性检查、差异对比、CSV 导入导出、曲库更新、TapTap 登录、CLI 与本地 HTTP 接口。CI 在 Windows / macOS / Ubuntu 三平台跑，Windows 上还会用 MinGW 编译 C 版并跑一遍曲库自检。

---

## 六、边界与风险

- **只对单机进度生效**。Phigros 是单机游戏，成绩存在你自己的云存档里，这个工具只改你自己的账号。
- **云端接口不是官方公开 API**。LeanCloud 的接口随时可能变；变了就退回「本地文件」模式，功能不受影响。
- **summary 的 RKS 由本地定数表重算**。定数表来自社区（[phi-plugin](https://github.com/Catrong/phi-plugin) 的 `info.csv`），若游戏刚更新、定数有变，云端列表显示的 RKS 可能与游戏内差一点。
- **定数表不含未来新增曲目**。新歌的定数缺失时，该曲对 RKS 的贡献按 0 计，不影响存档本身；
  游戏更新后可以用 `phisave meta update --url <地址>` 或在两版界面的「设置」页导入一份新的 `songs.csv`，不必等新版本。
- **不要拿它去改别人的号**。sessionToken 等于账号凭证，工具不会保存它，也不会发往除 TapTap 官方域名以外的任何地方。

---

## 七、致谢

格式与协议来自这些开源项目的工作：

[PhigrosLibrary](https://github.com/7aGiven/PhigrosLibrary) ·
[Phi-CloudAction-python](https://github.com/wms26/Phi-CloudAction-python) ·
[Phigrsaves](https://github.com/Bad0RANG3/Phigrsaves) ·
[PhiStore](https://github.com/html5syt/PhiStore) ·
[phi-plugin](https://github.com/Catrong/phi-plugin)

本项目与南京鸽游网络有限公司、TapTap 无任何关联。请自行承担修改存档的风险。

---

## 八、许可

[MIT License](LICENSE) © 2026 LTY-lty0712
