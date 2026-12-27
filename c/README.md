# PhiSave C 版

Phigros 云存档编辑器的 C 语言重写，带原生 Win32 界面。不依赖 Python，不需要运行库，单个 exe 双击即用。

## 构建

```bat
build.bat
```

需要 MinGW-w64 的 gcc（推荐 `winget install BrechtSanders.WinLibs.POSIX.UCRT`）。

产物是 `PhiSave.exe`，约 190 KB，无外部依赖（内置曲库 332 首已编译进程序）。

> **构建脚本里那几行环境变量不要删。** MinGW 的 as/ld 在含中文的路径下会报 `Illegal byte sequence`，
> 必须把临时目录指到 `C:\Temp` 并把 locale 设成 `C`，否则编译直接失败。

## 功能

### 云存档

顶栏第二个按钮（云图标）直接走 TapTap 官方 OAuth 设备码流程：

1. 弹窗给出 6 位授权码，并自动打开 `accounts.taptap.cn/device`
2. 手机或电脑浏览器里登录 TapTap、确认授权
3. 程序轮询到结果后自动换出 `sessionToken`，随即下载云存档并载入

全程不需要 Python、不需要 iTunes、不需要抓包。底层是自己实现的 WinHTTP 客户端 +
MD5 / SHA1 / HMAC-SHA1 / Base64（`pscrypto.c`），签名算法与官方 SDK 一致。

登录后顶栏第三个按钮（上箭头）就是**上传**：改完存档点一下，覆盖云端并重算 RKS。
上传前会弹确认框，上传后要在游戏里「同步云存档」才生效。

> 上传完成后会把新文件**重新下载回来比对 MD5**，不一致直接报错——指针已经切过去了，
> 这一步失败说明云端可能是坏档，别当成功处理。

**账号里还没有云端存档也能用**：登录时如果查询不到 `_GameSave` 记录，不算失败，
只记住账号 id 并提示「云端还没有存档记录」；这时点上传会用当前存档 `POST` 新建一条
（字段与更新完全一致，同 Python 版 `cloud.upload` 的新建分支），成功后记住新记录 id，
之后再上传就走 `PUT` 更新。新建时会弹专门的确认框，不会和「覆盖云端进度」混在一起。

对话框右上角有「国际服」开关。国际服走 `kviehlel.cloud.ap-sg.tapapis.com`
和独立的 client_id，与国服完全隔离，选错会提示登录失败。

> token 存在内存里，不落盘。换出来的 `sessionToken` 只用于 `X-LC-Session` 请求头。
>
> 排查问题看 `cloud_debug.log`（在 exe 同目录）。每次登录都会重写，里面记录了每一步的
> HTTP 状态、MAC 签名原文和响应体。

### 本地编辑

| 视图 | 内容 |
|---|---|
| 总览 | RKS（Φ + Best19 实时重算）、谱面统计、课题分、货币、章节进度条 |
| 剧情进度 | 第八/九章全部开关、曲目解锁位、生命档位、密码、completed 章节串 |
| 章节解锁 | 8 个批量操作：全通关、全解锁、Key 置位 / 清零、回退 |
| 成绩记录 | 曲库全部谱面表格（未玩过的标「未游玩」），可筛选、按任意列排序；选中或勾选后点「应用修改」会自动补记录；行首复选框 + 「全选 / 清空勾选」批量改分数 / ACC |
| 货币与解锁 | 5 种货币、课题分、三个隐藏曲解锁位、单曲解锁位 |
| 收藏与 Key | 328 个 Key 的五项状态与 flags，选中一行后可改类型位与 flags |
| 游戏设置 | 4 个开关 + 设备名 + 亮度 / 三种音量 / 偏移 / 按键缩放 + 曲库（定数表）自动获取 / 导入 |
| 玩家资料 | 显示 ID 开关、签名、头像、背景 |
| 原始数据 | 每个条目的版本、未知尾部字节数、告警汇总 |
| 改动预览 | 当前存档与原始文件逐项对比，列出所有待写入的改动 |

顶栏三个按钮：打开存档、原始备份（导出打开时的原始字节）、导出存档。支持拖放文件和命令行传路径。

## 字节级兼容性

格式与 Python 版 `phisave/` 完全一致，已用 `samples/demo_game_record.dat` 双向验证：

**C 解析 → C 重建**（每个条目与原始二进制逐字节比对）

```
gameKey      778e9451/778e9451  OK
gameProgress d3139980/d3139980  OK
settings     295db2c8/295db2c8  OK
user         77a72830/77a72830  OK
gameRecord   a0280130/a0280130  OK
```

**C 修改导出 → Python 解析**

字段值全部正确（含中文 UTF-8 字符串、浮点、位掩码），Python 侧 `format_warnings()` 为空。

RKS 计算一致：`14.514569`（demo 存档）。

> **ZIP 必须用 stored（method=0），不要改成 deflate。**
>
> 这一条是踩坑踩出来的：把 qiniu 上游戏自己上传的存档下载下来逐字段对比，
> 它写的是 `method=0 / csize==usize`。改成 deflate（method=8）后，Phigros 的解析器
> 会直接卡死在同步界面，云存档列表也不显示。
>
> 另外 local header 和 central directory 的 method 必须一致 —— 只改一处会让
> `zipfile` 报 `Bad CRC-32`，因为两份元数据冲突。

## 界面

Fluent / WinUI 风格：浅灰底 + 白色圆角卡片 + 等宽标签栏，全部用 GDI 手绘（`theme.c`），
不依赖 Direct2D / WinUI。

- 顶部：标题 + 三个图标按钮（打开 / 原始备份 / 导出），悬停有淡色圆角底
- 标签栏：9 个等宽页签，选中项有浅色底和 2px 下划线
- 内容：可滚动容器，每页由若干 `th_card()` 绘制的圆角卡片组成
- 基础信息页整页自绘（头像圆、图标行、四格统计、章节进度条）；其余页用原生控件轻薄嵌入卡片

> 表单控件保留系统原生 EDIT / BUTTON，这样输入法（中文 IME）、焦点、Tab 键都能正常工作。
> 完全自绘输入框会丢掉 IME 支持，得不偿失。

## 源码结构

```
src/
  psaes.c/h       AES-256-CBC + PKCS#7（固定 KEY/IV）
  pszip.c/h       ZIP 读写 + raw DEFLATE 解压 + CRC32
  pscodec.c/h     Reader/Writer：varshort、位打包 bool、字符串
  pssave.c/h      5 个条目的版本化 schema、数据模型、打包
  psmeta.c/h      曲目查找、RKS、谱面统计、曲库缓存导入/回退
  psmeta_data.c   由 data/songs.csv 生成（tools/gen_meta.py）
  pscrypto.c/h    MD5 / SHA1 / HMAC-SHA1 / Base64
  psjson.c/h      极简 JSON 取值（含原始子对象提取）
  pshttp.c/h      WinHTTP 封装（HTTPS、自定义头、二进制响应）
  pstaptap.c/h    设备码登录、换 sessionToken、下载云存档
  theme.c/h       Fluent 绘制：圆角卡片、文字、线性图标、自绘按钮
  ui_owner.c      自绘按钮（BS_OWNERDRAW + 悬停跟踪）
  ui_login.c      TapTap 授权对话框（后台线程 + PostMessage 回主线程）
  views.c         基础信息（自绘）/ 剧情 / 货币 / 设置 / 资料
  views2.c        章节快捷操作 / 成绩表 / Key 表 / 原始数据
  main.c          窗口框架、标签栏、滚动、文件操作
  t_*.c           自检程序（不参与 GUI 编译；t_meta_csv.c 曲库自检，t_cloud_create.c 云上传分支自检）
tools/
  mock_cloud.py   本地 mock LeanCloud，配合 t_cloud_create.c 验证云上传
```

### 曲库（定数表）在线更新

「游戏设置」页底部有曲库卡片：

- **自动获取最新**：点按钮即可，不用填地址。按顺序尝试社区源（Catrong/phi-plugin 的
  `resources/info/info.csv`，TSV 格式，自动转成 `songs.csv` 列）：
  jsDelivr → GitHub raw → jsDelivr fastly。第一个成功的就装上；全失败时状态栏会列出每个来源的原因。
- **手动导入**：在输入框填 `songs.csv` 或 phi-plugin `info.csv` 的 http(s) 地址或本地路径，点「导入」。

整份校验通过后写到 `%USERPROFILE%\.phisave\songs.csv`（设了 `PHISAVE_HOME` 就用它），
之后启动优先用缓存那份，曲名与 RKS 跟着新表算；「退回内置」删掉缓存回到编译进去的表。

- 与 Python 版共用同一个缓存文件与 `songs.json`，两边互相能读
- 校验规则同 `phisave/metaupdate.py`：缺列、定数非数字、id 重复、少于 50 首都整份拒绝
- 先写 `.tmp` 再原子替换，失败的导入不会动到已有缓存
- 缓存被改坏或解析不出曲目时自动退回内置表，不会让程序起不来
- 下载超时 20 秒（`ps_http_timeout_ms`），只影响这一次请求
- 环境变量 `PHISAVE_META_SOURCES`（分号分隔）可覆盖自动获取的候选来源（测试 / 自建镜像用）

重新生成编译进程序的内置曲库：

```bash
python tools/gen_meta.py
```

### 自检

```bash
# 曲库 CSV 解析 / 导入 / 回退 / TSV 转换 / 自动获取（72 项断言，用临时 PHISAVE_HOME，不碰真实缓存）
gcc -std=c11 -O2 -o t_meta_csv.exe src/t_meta_csv.c src/psmeta.c src/psmeta_data.c src/pshttp.c -lwinhttp
t_meta_csv.exe ../phisave/data/songs.csv
```

云端上传的两条分支（无记录时 `POST` 新建 / 有记录时 `PUT` 更新，以及失败路径）
用本地 mock LeanCloud 验证，不连真实云端：

```bash
# 在 c/ 目录下执行
# 1) 把 LC 地址改成本地 mock
sed 's#https://rak3ffdi.cloud.tds1.tapapis.cn#http://127.0.0.1:8798#' src/pstaptap.c > pstaptap_mock.c
# 2) 编译自检
gcc -std=c11 -O2 -I src -o t_cloud_create.exe src/t_cloud_create.c pstaptap_mock.c src/pscrypto.c src/pshttp.c src/psjson.c -lwinhttp
# 3) 起 mock 服务并运行（需要 Python 3）
python tools/mock_cloud.py t_cloud_create.exe
```

## 已知限制

- 曲库自动获取 / 导入在 UI 线程同步下载：单个来源超时 20 秒，三个来源都不可达时界面最多等 60 秒。
- 云端新建 `_GameSave` 的流程只对本地 mock 服务验证过（见下），没有用真实账号实跑；
  首次使用建议先确认账号有备份。

## 改动预览

标签栏最后一页「改动预览」会把当前内存里的存档和**打开时的原始文件**做逐项对比：

- 章节开关、货币、课题分、解锁位：`旧值 → 新值`
- Key：按「多少个 Key 的类型位变了 / flags 变了」汇总
- 成绩：逐条列出 `分数 / ACC` 变化、新增的难度（`未游玩 → 分数 / ACC`）、清除的难度（`分数 / ACC → 已清除`）
  以及新增 / 删除的成绩记录（最多 20 条，其余合并计数）
- 设置 / 资料：所有数值与字符串
- RKS：重算前后的对比

「章节解锁」页顶部也会实时显示「当前已累积 N 项改动」，点完批量操作立刻能看到数字变化。

实现上不拷贝整个存档，而是用保留的 `original` 字节重新解析一份基线，再和当前结构比对。
这样既保证基线绝对准确，也不用维护深拷贝。
- 圆角用 GDI `RoundRect` 绘制，高 DPI 下边缘会有轻微锯齿（未做超采样）。
