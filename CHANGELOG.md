# 变更日志

格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，
版本号遵循 [语义化版本](https://semver.org/lang/zh-CN/)。

## [Unreleased]

## [1.18.3] - 2026-12-27

### 修复
- **C 版成绩页列出曲库全部曲目**（与 Python 版 1.18.2 对齐）
  - 按「曲库 × 存在难度」+ 存档中曲库查不到的未知记录生成表格，没玩过的谱面标「未游玩」；
    选中或勾选后点「应用修改」会自动补一条成绩记录，分数 / ACC 留空时不会写脏数据
  - 勾选状态分记录位图与虚拟行位图两份，补记录后勾选自动迁移不丢；批量填充 / 全部 Φ / 清除同样支持未游玩行
  - 改动预览（C 版 `psdiff.c` 与 Python 版 `phisave/diff.py`）支持报告新增 / 清除的难度与新增 / 删除的记录，
    例如 `新增成绩记录 [曲名]：EZ 888888 / 88.80%`
  - 修复 `psdiff.c` 记录 FC 变化只在首次计入的问题

## [1.18.2] - 2026-12-27

### 修复
- **成绩页列出曲库全部曲目**：之前只列存档 `gameRecord.records` 里已有的记录，存档里只有 151 首时
  就算选了 EZ（332 首全都有 EZ）也只有 151 首
  - 现在按「曲库 + 存档」合并：曲库里还没玩过的曲目也会列出，标成「未游玩」并带「添加」按钮；
    点「添加」或直接批量填充 / 全部 Φ 会自动补一条记录，导出时一并写回存档
  - 存档里有、曲库里查不到的未知曲目仍然保留；难度筛选逻辑不变（例如 AT 只列 59 首有定数的曲目）
  - 勾选状态改用曲名 key 记录，添加记录后勾选不丢；批量清除只清已有成绩，不会凭空新建记录
  - 「游戏顺序」改为按曲库顺序排列（与游戏章节顺序一致），添加记录后行不会跳动

## [1.18.1] - 2026-12-27

### 修复
- **成绩页难度筛选只显示该难度存在的曲目**：切到 EZ / HD / IN / AT 时，曲库里没有该难度定数
  （比如多数歌没有 AT）且存档里也没有该难度成绩的曲目不再列出，不再把全部曲目都返回
  - 「仅显示已游玩」、全选、批量填充 / 全部 Φ / 批量清除的目标也同步只包含当前难度存在的曲目，
    避免给没有该难度的歌添加成绩
  - 曲库里查不到的未知曲目（如尚未收录的新歌）仍会保留，不会被筛掉

## [1.18.0] - 2026-12-27

### 新增
- **TapTap 账号登录（Python 版）**：不用再手动抓 sessionToken
  - 新增 `phisave/taptap.py`：OAuth 2.0 设备码流程（申请授权码 → 浏览器登录确认 →
    MAC 签名取资料 → 向 LeanCloud 换 `sessionToken`），与 C 版 `pstaptap.c` 同一套接口
  - 图形界面「连接云存档」弹窗新增 **TapTap 登录获取**：显示授权码并自动打开浏览器，
    前端定时查询进度，登录成功后自动填入 sessionToken 并下载云存档
  - 本地服务新增 `POST /api/taptap/start` 与 `POST /api/taptap/poll`（都要本地校验令牌）；
    登录流程只存在内存里，`sessionToken` 不落盘
  - CLI 新增 `phisave login [--intl] [--no-browser] [-o FILE]`；
    `phisave fetch` / `phisave upload` 支持 `--login`，先登录再拉取 / 上传
  - `tools/get_token_web.py` 改为调用 `phisave/taptap.py`，不再重复一套实现

### 测试
- 新增 34 项（`tests/test_taptap.py`：设备码解析、轮询状态机、换 token、服务端接口、CLI），共 191 项

## [1.17.0] - 2026-12-27

### 新增
- **Linux 支持**：
  - `start.sh` 重写：自动找 `python3` / `python`，缺 Python 时给出明确提示
  - Release 新增 `PhiSave-<ver>-linux-x86_64`（PyInstaller 单文件，`packaging/phisave-linux.spec`）
  - 桌面入口 `packaging/phisave.desktop` 与安装脚本 `packaging/install-linux.sh`
    （装到 `~/.local/bin/phisave`、应用菜单与图标，不需要 root）
  - `_open()` 在 Linux 上优先 `xdg-open`，没有桌面环境时再退回 `webbrowser`
- **Android / iOS 支持**（BeeWare Briefcase + Toga WebView）：
  - 新增移动端入口 `mobile/src/phisave_mobile/`：Toga 窗口里放原生 WebView，
    加载本机 `http://127.0.0.1:<port>/` 上的编辑器；退出时停掉本地服务
  - `pyproject.toml` 新增 `[tool.briefcase]` 配置（Android 允许回环明文 HTTP、
    arm64-v8a + x86_64；iOS 直接可用），`tools/sync_mobile.py` 把核心包同步到
    `mobile/src/phisave/`（生成物，已忽略）
  - 移动端 WebView 没有文件选择与下载能力：`/api/config` 增加 `mobile` 字段，
    界面据此隐藏「打开本地文件 / 导出 / 原始备份 / CSV 导入导出」，改成引导用
    TapTap 云存档（输入 sessionToken → 下载 → 编辑 → 上传）；`phisave gui --mobile`
    可以在桌面上预览这套移动端界面
  - CI 新增 `build-android`（产出 debug 签名 APK）与 `build-ios`（模拟器构建 + 未签名 IPA；
    Xcode 26 真机 SDK 不允许 ad-hoc 签名，改为 `CODE_SIGNING_ALLOWED=NO` 并跳过支持包脚本的
    `codesign`，产物不含任何签名），macOS 任务固定用 `macos-15-intel` / `macos-26-intel`，
    Release 附件新增 `PhiSave-<ver>-android.apk` 与 `PhiSave-<ver>-ios-unsigned.ipa`
- 图标：`tools/gen_icon.py` 用纯标准库生成 `packaging/phisave.png`（256）与
  `mobile/icon.png`（512）

### 变更
- `phisave/server.py` 抽出 `create_server(port, mobile=False)`，`serve()` 复用它；
  移动端在后台线程里直接 `serve_forever()`
- `tools/gen_version.py` 现在同时同步 `pyproject.toml` 里 `[tool.briefcase]` 的 version，
  `tests/test_version.py` 校验一致

### 测试
- 新增 4 项（`/api/config` 的 mobile 标志、`create_server` 属性、`gui --mobile`、
  briefcase 版本一致），共 157 项

## [1.16.0] - 2026-12-20

### 修复
- **便携版 exe / `phisave gui` 还是打开默认浏览器（Chrome 标签页）而不是独立窗口**，三处原因一起修：
  - 等窗口的超时从 12 秒放到 30 秒。Chrome / Edge 第一次用新 profile 启动实测要 4~8 秒，
    机器慢或杀软扫新目录更久，之前一超时就误判失败、转头又去开默认浏览器
  - 认窗口不再只看类名 `Chrome_WidgetWin_1`：QQ、微信、VS Code、钉钉这些 Electron 应用的
    窗口类名一样，会被误当成自己的窗口（结果关掉它们服务才退、自己的窗口关了却不退）。
    现在要「进程 exe 就是刚启动的那个浏览器 + 窗口标题含 `PhiSave`」才算，标题一直没变
    （页面没加载出来）时超时后仍按 exe 认
  - 开窗改到后台线程，`serve_forever` 立刻开始处理请求——之前等窗口那几秒里服务还没响应，
    窗口先弹出来但页面转圈
  - 浏览器查找加一层兜底：固定路径、注册表 App Paths 都没有时，看系统默认浏览器的 exe
    是不是 Chromium 系（Chrome / Edge / Chromium / Brave / Vivaldi）也能用
  - 启动参数加 `--disable-background-networking` 等开关，新 profile 冷启动窗口出来的时间
    实测从 8 秒降到 3~5 秒
- 开窗过程写日志 `%USERPROFILE%\.phisave\gui.log`（保留最近 32 KB）：选了哪个浏览器、
  窗口多久出来、有没有回退默认浏览器，出问题时一看就知道
- `tests/test_gui_window.py` 14 → 22 项

## [1.15.0] - 2026-12-19

### 新增
- **Python 版双击开独立窗口**：便携版 exe 与 `phisave gui` 默认改用 Edge / Chrome 的
  `--app` 模式打开界面——没有地址栏、没有标签页，任务栏里就是一个独立应用；关掉窗口
  本地服务跟着退出。找不到 Edge / Chrome（或窗口没起来）时自动退回系统默认浏览器
  - `phisave gui --browser` 可强制用默认浏览器；`--no-browser` 仍然只起服务
  - 独立窗口用系统临时目录里的专属配置目录（`%TEMP%\phisave-app-<port>`），
    不碰用户平时用的浏览器配置，关窗后自动清理
  - 关窗检测盯的是窗口句柄而不是启动器进程（Edge 的启动器把活交出去后几百毫秒就退了）
- 测试：`tests/test_gui_window.py` 新增 14 项（找浏览器、启动参数、窗口出现/超时/启动失败、
  关窗退出、回退默认浏览器、CLI 开关）

## [1.14.0] - 2026-12-19

### 新增
- **自动获取最新曲库**：不用再自己找 `songs.csv` 地址
  - Python：`phisave meta update` 不填 `--url` 即自动获取；Web 界面设置页新增「自动获取最新」按钮
  - C 版：设置页曲库卡片新增「自动获取最新」按钮
  - 候选来源为社区源 Catrong/phi-plugin 的 `resources/info/info.csv`
    （jsDelivr → GitHub raw → jsDelivr fastly），逐个尝试、第一个成功的就装上；
    全失败时报错里列出每个来源的原因
- 输入格式自动识别：除了 `songs.csv`，也能直接导入 phi-plugin 的 `info.csv`（TSV），
  自动转成 `songs.csv` 的列（`id,name,composer,illustrator,EZ,HD,IN,AT`）再整份校验
- 导入结果会报告比之前的曲库多 / 少了几首（`added` / `removed` 字段，CLI 与 Web 都会显示）
- 环境变量 `PHISAVE_META_SOURCES`（分号分隔）可覆盖自动获取的候选来源（测试 / 自建镜像用）
- C 版 `t_meta_csv.c` 断言 52 → 72 项（新增 TSV 转换、自动获取成功 / 全失败、不认识的 TSV 拒绝）；
  Python `tests/test_metaupdate.py` 新增 9 项（TSV 转换、自动获取顺序、全失败、CLI、Web 接口）

## [1.13.0] - 2026-12-19

### 新增
- **C 版成绩记录页支持复选框批量修改**：表格每行前有复选框，筛选卡新增「全选」与
  「清空勾选」，勾选若干行后填分数 / ACC 点「应用修改」即可一次改完所有勾选项
  （未勾选任何行时仍只改列表里选中的那一行，行为不变）；编辑卡右侧实时显示
  「已勾选 N 条 · 点「应用修改」批量生效」
- 勾选状态按（谱面, 难度）保存，筛选、排序、重建列表都不会丢；切换页面 / 换存档时清空
- 批量修改沿用单条的一致性规则：分数 1000000 自动置 FC 与 ACC 100，ACC 100 且已 FC
  则分数补齐 1000000

### 修复
- 内置曲库更新到 4.2.0：329 → **332 首**，补上 `WrittenLines.Iris`、
  `PierrotFixer.ルゼ`、`NeverSayGoodbye.黒魔`；`chapters.json` 新增 `Rizline` 章节
  （`FrozenHeart.A39沙包P` 从 `Single` 移入）
- C 版成绩页曲名筛选框改为实时过滤（`main.c` 之前漏转发编辑框的 `EN_CHANGE`）
- C 版成绩页筛选同时匹配曲库里的显示名，输入日文 / 原名也能搜到

## [1.12.0] - 2026-12-19

### 新增
- **C 版云端无记录时新建 `_GameSave`**：登录后若账号还没有云端存档，不再报错退出，
  而是记住账号并提示；点上传时用当前存档 `POST` 新建一条（字段与更新完全一致），
  成功后记住新记录 id，之后上传走 `PUT` 更新。新建有专门的确认框，与「覆盖云端进度」区分
- C 版新增 `t_cloud_create.c` + `c/tools/mock_cloud.py`：用本地 mock LeanCloud 验证
  新建 / 更新 / 服务端报错 / 201 缺 objectId / 空账号查询 六种情况，不连真实云端

### 修复
- C 版上传到云端时，上传按钮不再要求「先下载过一次」——登录成功即可用

## [1.11.0] - 2026-12-19

### 新增
- **C 版曲库（定数表）在线更新**：设置页底部新增曲库卡片，填 `songs.csv` 的
  http(s) 地址或本地路径点「导入」，缓存到 `%USERPROFILE%\.phisave\songs.csv` 并优先于
  编译进去的表，曲名与 RKS 立即按新表重算；「退回内置」删掉缓存
- 缓存路径与 `songs.json` 格式同 Python 版，两边互相能读；导入前整份校验
  （缺列 / 定数非数字 / id 重复 / 少于 50 首都拒绝），先写 `.tmp` 再原子替换
- 缓存被改坏时自动退回内置表；`PHISAVE_HOME` 环境变量可改缓存目录（测试用）
- C 版新增 `t_meta_csv.c` 自检（49 项断言），CI 的 Windows 任务里会编译并运行

### 修复
- C 版 HTTP 封装支持 `host:port` 形式，之前带端口的地址（本地服务、非标准端口数据源）
  会报「发送请求失败（87）」
- C 版 HTTP 封装新增可调超时 `ps_http_timeout_ms`，曲库下载用 20 秒，避免界面卡太久

## [1.10.0] - 2026-12-13

### 新增
- **曲库（定数表）在线更新**：`phisave meta update --url <地址或本地路径>` 导入一份新的
  `songs.csv`，缓存到 `~/.phisave/songs.csv`，之后优先用它；`phisave meta reset` 退回内置表
- 界面上在「游戏设置」页底部有对应卡片，可以填地址导入 / 一键退回，导入后曲名与 RKS 立刻重算
- 导入前整份校验：缺列、定数不是数字、曲目 id 重复、条数过少都直接拒绝，不做部分合并
- 缓存文件被改坏时自动退回内置表，不会让程序起不来
- 不内置下载地址——仓库是私有的，raw 链接要 token，社区镜像又不稳定，
  与其留一个 404 的默认值，不如让用户显式给地址

## [1.9.0] - 2026-12-13

### 新增
- **Release 自动化**：打 tag（`v1.9.0` 这种）就自动编译 C 版、打 wheel 与源码包、
  打 PyInstaller 便携版，生成 `SHA256SUMS.txt` 并发布 Release，说明取自 CHANGELOG
- 版本号以 tag 为准，与 `phisave/_version.py` 不一致时直接失败，避免发出错版本的包
- **PyInstaller 便携版**：单文件约 8 MB，双击开界面，不装 Python 也能用；
  带参数时按命令行子命令走，在 cmd / PowerShell 里会附着到当前控制台
- C 版改为静态链接 + strip，约 180 KB

### 修复
- `pyproject.toml` 里去掉已弃用的 `License ::` classifier

## [1.8.0] - 2026-12-13

### 新增
- **C 版「收藏 Key」页可编辑**：选中一行后，底部编辑卡能改五个类型位
  （已读 / 单曲 / 收藏 / 曲绘 / 头像）和 flags 数值，与 Python 版功能对齐
- flags 填空格或逗号分隔的 0~255 整数；个数与勾选的类型数不一致时
  自动补齐或截断——存档里这是个硬约束，对不上游戏会整行丢弃
- 改完只重画那一行，不重建整张表，324 个 Key 的列表不会闪

### 修复
- C 版 Key 列表的控件 ID 与成绩页筛选框撞号（都用了 2101），换成独立 ID

## [1.7.0] - 2026-12-13

### 新增
- **C 版窗口缩放重排**：拖动改变窗口大小时，页面按新宽度重建，卡片、
  表格列宽、进度条都跟着自适应。之前缩窗口会把右侧内容裁掉——
  编辑框和「导出到文件 / 上传到云端」按钮直接看不见
- 拖动过程中不重建（120ms 防抖），松手后才重排，不会边拖边闪
- 重排后保留原来的滚动位置，正在编辑的输入框内容也不会丢

### 修复
- C 版成绩页底部提示文字在窄窗口下顶出卡片右边缘：改为按剩余宽度
  在完整版 / 短句 / 极短版之间切换，并用 `SS_ENDELLIPSIS` 兜底

## [1.6.0] - 2026-12-13

### 新增
- **撤销 / 重做**：`Ctrl+Z` / `Ctrl+Y`，顶栏也有按钮；最多 40 步。
  以「用户手势」为单位记录快照，批量操作、CSV 导入、章节快捷操作都能整步撤销
- 拖动滑块等连续改动按 400ms 合并成一步，不会把撤销栈刷满
- 输入框内按 `Ctrl+Z` 不劫持，仍交给浏览器做文本撤销

## [1.5.0] - 2026-12-13

### 新增
- 成绩表 **CSV 导入导出**：导出 324 首曲目 × 4 难度的分数 / ACC / FC，
  可在 Excel 里改完再导回。空单元格表示「这一项不动」，所以能只填要改的格子
- 导出带 UTF-8 BOM，Excel 直接打开不乱码
- 导入只统计真正变化的行（原样导回显示「已更新 0 首」），ACC 按 4 位小数容差比较

## [1.4.0] - 2026-12-13

### 新增
- Python 端补齐**改动预览**页：当前存档与打开时的原始文件逐项对比，按剧情进度 /
  收藏 Key / 成绩记录 / 游戏设置 / 玩家资料分组，附 RKS 前后值；最多列出 20 条成绩改动
- 新增 `phisave/diff.py` 与 `POST /api/diff`；浮点按 float32 精度放宽容差，
  避免「没改过」的字段被误报

### 修复
- C 版上传后补上**回读 MD5 校验**：下载新文件比对，不一致直接报错，
  不再出现「指针已切换但文件是坏的」这种情况

## [1.3.0] - 2026-12-13

### 新增
- 成绩记录页支持**勾选批量修改**：每行前面有复选框，表头复选框支持全选 / 取消全选，
  部分选中时显示半选态；「全选筛选结果」「清空选择」两个快捷按钮
- 批量操作（填充分数 / ACC、全部 Φ、清除成绩）优先作用于勾选项，未勾选时才退回筛选结果，
  操作栏实时显示「已选 N 条」
- 批量填充的分数 / ACC 输入值会在重绘后保留，不会因为勾选动作被清空

## [1.2.0] - 2026-12-13

### 新增
- `pyproject.toml`：可 `pip install -e .`，装完直接敲 `phisave`；wheel 里带上
  界面与曲库，不再依赖仓库目录结构
- `tests/`：78 条 pytest 用例，覆盖编解码原语、版本化 schema、无损往返、
  一致性检查、CLI 与本地 HTTP 接口
- GitHub Actions：三平台跑测试，Windows 额外用 MinGW 编译 C 版并上传产物
- `tools/gen_version.py`：从 `phisave/_version.py` 生成 `c/src/psversion.h`，
  `--check` 模式供 CI 校验两版版本号一致
- C 版标题栏与头部显示版本号
- `CHANGELOG.md`

### 变更
- `web/` 与 `data/` 移入 `phisave/` 包内，作为 package data 一起分发
- 版本号收敛到 `phisave/_version.py` 单一来源，`cloud.APP_VERSION` 改为派生

### 修复
- **Python 版重建存档时用了 deflate 压缩**。云端真实存档是 `method=0`（stored），
  改成 deflate 后 Phigros 会卡死在同步界面。现已固定为 stored，并加回归测试
- `set` 子命令的路径语法 `gameProgress.money.4=999` 实际不可用（裸数字段被当成
  字典键，抛 `TypeError`）。现在列表下标与字典键都能正确解析
- Web 端 `/api/build` 用新建的 `SaveFile` 打包，导致未知 ZIP 条目与解析失败的
  条目被丢弃。改为复用会话中的对象，「无损往返」在 Web 路径上同样成立

## [1.1.0] - 2026-12-06

### 新增
- `c/`：C 语言重写，Win32 原生界面，自实现 AES / ZIP / MD5 / SHA1 / HMAC-SHA1 /
  WinHTTP，产物为单个 `PhiSave.exe`
- 「改动预览」页：当前存档与打开时的原始字节逐项对比
- 章节快捷操作、成绩表、Key 表等批量视图

### 变更
- 第九章表层 / 里层字段完整支持到 `gameProgress` v6

## [1.0.0] - 2026-12-06

### 新增
- 解析与重建 `game_record.dat` 全部 5 个条目（`gameProgress` v1~v6、
  `gameKey` v1~v3、`gameRecord`、`settings`、`user`）
- 本地 Web 界面（`127.0.0.1`，页面内一次性令牌）
- 命令行：`info` / `dump` / `apply` / `set` / `unlock` / `fetch` / `upload` / `gui`
- TapTap 设备码授权与 LeanCloud 云存档读写，上传后回读校验 MD5
- 一致性检查、原始备份、无损往返
- `docs/format.md` 完整二进制规格

[Unreleased]: https://github.com/LTY-lty0712/PhiSaveEditor/compare/v1.6.0...HEAD
[1.6.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.6.0
[1.5.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.5.0
[1.4.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.4.0
[1.3.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.3.0
[1.2.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.2.0
[1.1.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.1.0
[1.0.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.0.0
