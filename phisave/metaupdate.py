"""曲库（定数表）在线更新。

内置的 ``phisave/data/songs.csv`` 是发版时打包的那一份。游戏更新加了新曲之后，
内置表里查不到，这些曲子的 RKS 就会少算。这个模块负责把新的曲库装到用户目录
（``~/.phisave/songs.csv``），下次启动优先用缓存那份。

两种用法：

- **自动获取最新**：不传 URL 时按顺序尝试 ``LATEST_SOURCES`` 里的社区源
  （Catrong/phi-plugin 的 ``resources/info/info.csv``，TSV 格式，会自动转成
  ``songs.csv`` 的列格式），第一个成功的就装上。源站挂了会自动换下一个。
- **手动导入**：传任意 http(s) 地址或本地路径，格式可以是 ``songs.csv``，
  也可以是 phi-plugin 的 ``info.csv``。

设计上的取舍：

- **内置一组社区源候选，而不是只认一个地址**。社区镜像随时可能没，所以逐个尝试，
  并把每个来源的失败原因都带回来；全部失败时明确报错，不会悄悄退回内置表。
- **严格校验**。表格式错一行就整份拒绝，不做部分合并——曲库错位比缺数据更难查。
- **缓存可以随时清掉**，清掉就退回内置表，不会把程序搞坏。
"""

from __future__ import annotations

import csv
import io
import json
import os
import time
import urllib.parse
import urllib.request

from . import meta

#: 缓存路径统一由 ``phisave.meta`` 提供，避免两处各算一遍导致不一致。
#: 测试里 monkeypatch ``meta.CACHE_CSV`` / ``meta.CACHE_META`` 即可。

#: 一份合法曲库至少要有这些列
REQUIRED_COLUMNS = ("id", "EZ", "HD", "IN")

#: 下载体积上限，防止把奇怪的东西整个读进内存
MAX_BYTES = 2 * 1024 * 1024

#: 曲目数下限。少于此数基本可以断定文件不对（现在内置 300+ 首）
MIN_ROWS = 50

TIMEOUT = 20

#: 自动获取最新曲库时的候选来源（按顺序尝试，第一个成功就用）。
#: 都是 Catrong/phi-plugin 的 ``resources/info/info.csv``：TSV，列比 songs.csv 多，
#: 导入时会自动转成 songs.csv 的列格式。优先走 jsDelivr（国内一般能直连），
#: 再是 GitHub raw，最后是 jsDelivr 的 fastly 节点。
#: 环境变量 ``PHISAVE_META_SOURCES``（分号分隔）可以覆盖这份列表（测试 / 镜像用）。
LATEST_SOURCES = (
    "https://cdn.jsdelivr.net/gh/Catrong/phi-plugin@main/resources/info/info.csv",
    "https://raw.githubusercontent.com/Catrong/phi-plugin/main/resources/info/info.csv",
    "https://fastly.jsdelivr.net/gh/Catrong/phi-plugin@main/resources/info/info.csv",
)

#: songs.csv 的列；phi-plugin 的 info.csv 转过来时按这个顺序输出
SONGS_COLUMNS = ("id", "name", "composer", "illustrator", "EZ", "HD", "IN", "AT")


class MetaError(Exception):
    """导入失败。消息直接给用户看。"""


def latest_sources() -> list[str]:
    """自动获取时按顺序尝试的来源列表。"""
    env = (os.environ.get("PHISAVE_META_SOURCES") or "").strip()
    if env:
        return [u.strip() for u in env.split(";") if u.strip()]
    return list(LATEST_SOURCES)


def is_phi_table(text: str) -> bool:
    """判断是不是 phi-plugin 的 info.csv（TSV，表头有 song 列）。"""
    first = text.split("\n", 1)[0].rstrip("\r")
    if "\t" not in first:
        return False
    cols = [c.strip() for c in first.split("\t")]
    return "id" in cols and "song" in cols and "EZ" in cols and "HD" in cols and "IN" in cols


def convert_phi(text: str) -> str:
    """把 phi-plugin 的 info.csv（TSV）转成 songs.csv 的列格式。

    只保留 id / name / composer / illustrator / EZ / HD / IN / AT；
    定数缺失的难度留空（与 songs.csv 一致）。空 id 的行丢掉。
    """
    reader = csv.DictReader(io.StringIO(text), delimiter="\t")
    out = io.StringIO()
    w = csv.writer(out, lineterminator="\n")
    w.writerow(SONGS_COLUMNS)
    for row in reader:
        sid = (row.get("id") or "").strip()
        if not sid:
            continue
        name = (row.get("song") or "").strip() or sid
        vals = [sid, name] + [(row.get(k) or "").strip() for k in SONGS_COLUMNS[2:]]
        w.writerow(vals)
    return out.getvalue()


# --------------------------------------------------------------------------
# 读取
# --------------------------------------------------------------------------


def _read_url(url: str) -> tuple[str, str]:
    """返回 (文本, 来源说明)。支持 http(s)://、file:// 和本地路径。"""
    parsed = urllib.parse.urlparse(url)
    if parsed.scheme in ("http", "https"):
        req = urllib.request.Request(url, headers={"User-Agent": "phisave-meta-update"})
        try:
            with urllib.request.urlopen(req, timeout=TIMEOUT) as resp:
                raw = resp.read(MAX_BYTES + 1)
        except Exception as exc:  # URLError / HTTPError / socket.timeout ...
            raise MetaError(f"下载失败：{exc}") from exc
        if len(raw) > MAX_BYTES:
            raise MetaError(f"文件超过 {MAX_BYTES // 1024} KB，不像是曲库表")
        return _decode(raw), url

    # file:// 或者直接给了路径
    path = urllib.request.url2pathname(parsed.path) if parsed.scheme == "file" else url
    if not os.path.exists(path):
        raise MetaError(f"文件不存在：{path}")
    try:
        with open(path, "rb") as f:
            raw = f.read(MAX_BYTES + 1)
    except OSError as exc:
        raise MetaError(f"读取失败：{exc}") from exc
    if len(raw) > MAX_BYTES:
        raise MetaError(f"文件超过 {MAX_BYTES // 1024} KB，不像是曲库表")
    return _decode(raw), os.path.abspath(path)


def _decode(raw: bytes) -> str:
    for enc in ("utf-8-sig", "utf-8", "gb18030"):
        try:
            return raw.decode(enc)
        except UnicodeDecodeError:
            continue
    raise MetaError("文件不是 UTF-8 或 GB18030 编码，没法解析")


# --------------------------------------------------------------------------
# 校验
# --------------------------------------------------------------------------


def validate(text: str) -> dict:
    """解析并校验，返回统计信息。任何一处不对就抛 MetaError。"""
    reader = csv.DictReader(io.StringIO(text))
    header = [h.strip() for h in (reader.fieldnames or [])]
    missing = [c for c in REQUIRED_COLUMNS if c not in header]
    if missing:
        raise MetaError(f"缺少必需的列：{'、'.join(missing)}")

    rows = 0
    seen: set[str] = set()
    dupes: list[str] = []
    bad_ids: list[str] = []
    for row in reader:
        sid = (row.get("id") or "").strip()
        if not sid:
            continue
        if sid in seen:
            dupes.append(sid)
        seen.add(sid)
        rows += 1
        if len(bad_ids) < 5:
            for diff in ("EZ", "HD", "IN", "AT"):
                v = (row.get(diff) or "").strip()
                if v and meta._num(v) is None:
                    bad_ids.append(f"{sid}/{diff}={v}")

    if bad_ids:
        raise MetaError("定数不是数字：" + "，".join(bad_ids))
    if rows < MIN_ROWS:
        raise MetaError(f"只有 {rows} 首曲目，少于 {MIN_ROWS} 首，判定为不完整")
    if dupes:
        raise MetaError(f"有重复的曲目 id：{'、'.join(dupes[:5])}")

    return {"rows": rows, "columns": header}


# --------------------------------------------------------------------------
# 安装 / 查询 / 回退
# --------------------------------------------------------------------------


def install(url: str | None = None) -> dict:
    """装一份曲库缓存。

    - ``url`` 为空 / ``None``：自动获取最新——按顺序尝试 :func:`latest_sources`，
      第一个成功的就用；全部失败抛 :class:`MetaError`，消息里列出每个来源的原因。
    - 否则从 ``url``（http(s)://、file:// 或本地路径）拉取并导入；输入可以是
      ``songs.csv``，也可以是 phi-plugin 的 ``info.csv``（自动转列）。
    """
    if url is None or not str(url).strip():
        return _install_latest()
    return _install_one(str(url).strip())


def _install_one(url: str) -> dict:
    text, source = _read_url(url)
    if is_phi_table(text):
        text = convert_phi(text)
    info = validate(text)

    old_ids = {s["id"] for s in meta.songs()}

    os.makedirs(meta.HOME, exist_ok=True)
    tmp = meta.CACHE_CSV + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="") as f:
        f.write(text if text.endswith("\n") else text + "\n")
    os.replace(tmp, meta.CACHE_CSV)

    with open(meta.CACHE_META, "w", encoding="utf-8") as f:
        json.dump(
            {"source": source, "installed_at": int(time.time()), **info},
            f,
            ensure_ascii=False,
            indent=2,
        )

    meta.reload()
    new_ids = {s["id"] for s in meta.songs()}
    return {
        **info,
        "source": source,
        "added": len(new_ids - old_ids),
        "removed": len(old_ids - new_ids),
    }


def _install_latest() -> dict:
    errs: list[str] = []
    for url in latest_sources():
        try:
            info = _install_one(url)
        except MetaError as exc:
            errs.append(f"{url}：{exc}")
            continue
        info["auto"] = True
        return info
    raise MetaError("自动获取失败（所有来源都不可用）：\n" + "\n".join(errs))


def status() -> dict:
    """当前生效的是哪份表。"""
    if os.path.exists(meta.CACHE_CSV):
        info = {}
        try:
            with open(meta.CACHE_META, encoding="utf-8") as f:
                info = json.load(f)
        except (OSError, ValueError):
            pass
        return {
            "source": "cache",
            "path": os.path.normpath(meta.CACHE_CSV),
            "url": info.get("source") or "",
            "installed_at": info.get("installed_at") or 0,
            "rows": len(meta.songs()),
        }
    return {
        "source": "builtin",
        "path": os.path.normpath(os.path.join(meta._DATA, "songs.csv")),
        "url": "",
        "installed_at": 0,
        "rows": len(meta.songs()),
    }


def reset() -> bool:
    """删掉缓存，退回内置表。返回是否真的删掉了东西。"""
    removed = False
    for p in (meta.CACHE_CSV, meta.CACHE_META):
        try:
            os.remove(p)
            removed = True
        except FileNotFoundError:
            pass
        except OSError as exc:
            raise MetaError(f"删除失败：{exc}") from exc
    meta.reload()
    return removed
