# 变更日志

格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，
版本号遵循 [语义化版本](https://semver.org/lang/zh-CN/)。

## [Unreleased]

### 计划中
- Python 界面补齐「改动预览」页（C 版已有）
- C 版上传后回读 MD5 校验、云端无记录时新建
- C 版成绩表同步支持批量勾选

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

[Unreleased]: https://github.com/LTY-lty0712/PhiSaveEditor/compare/v1.3.0...HEAD
[1.3.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.3.0
[1.2.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.2.0
[1.1.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.1.0
[1.0.0]: https://github.com/LTY-lty0712/PhiSaveEditor/releases/tag/v1.0.0
