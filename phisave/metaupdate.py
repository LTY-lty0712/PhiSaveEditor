"""曲库（定数表）在线更新。

内置的 ``phisave/data/songs.csv`` 是发版时打包的那一份。游戏更新加了新曲之后，
内置表里查不到，这些曲子的 RKS 就会少算。这个模块让用户从任意 URL 或本地文件
导入一份新的 ``songs.csv``，存到用户目录，下次启动优先用缓存那份。

设计上的取舍：

- **不内置下载地址**。仓库是私有的，raw 链接需要 token；社区镜像又随时可能没。
  所以只接受用户显式给的 URL 或路径，避免出现"默认地址 404 但功能看起来正常"。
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


class MetaError(Exception):
    """导入失败。消息直接给用户看。"""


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


def install(url: str) -> dict:
    """从 url 拉一份曲库并装成缓存。返回统计信息。"""
    text, source = _read_url(url)
    info = validate(text)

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
    return {**info, "source": source}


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
