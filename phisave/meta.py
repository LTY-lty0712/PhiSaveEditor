"""曲目元数据与 RKS 计算。"""

from __future__ import annotations

import csv
import json
import os

DIFFS = ("EZ", "HD", "IN", "AT", "Legacy")

_HERE = os.path.dirname(os.path.abspath(__file__))
_DATA = os.path.join(_HERE, "data")
_CSV = os.path.join(_DATA, "songs.csv")

#: 用户导入的曲库缓存。存在就用它，删掉就退回内置表。
#: 路径放在这里是为了避免 meta ←→ metaupdate 循环导入。
HOME = os.environ.get("PHISAVE_HOME") or os.path.join(os.path.expanduser("~"), ".phisave")
CACHE_CSV = os.path.join(HOME, "songs.csv")
CACHE_META = os.path.join(HOME, "songs.json")

_songs: list[dict] | None = None
_index: dict[str, dict] | None = None
_source: str = "builtin"


def reload() -> None:
    """丢掉内存里的曲库，下次访问重新读盘。导入/回退曲库后必须调一次。"""
    global _songs, _index, _source
    _songs = None
    _index = None
    _source = "builtin"


def source() -> str:
    """``cache`` 表示用的是用户导入的表，``builtin`` 表示内置表。"""
    songs()  # 触发一次加载，_source 才有值
    return _source


def songs() -> list[dict]:
    global _songs, _source
    if _songs is None:
        path = CACHE_CSV if os.path.exists(CACHE_CSV) else _CSV
        _source = "cache" if path == CACHE_CSV else "builtin"
        rows: list[dict] = []
        if os.path.exists(path):
            try:
                with open(path, encoding="utf-8-sig") as f:
                    for row in csv.DictReader(f):
                        sid = (row.get("id") or "").strip()
                        if not sid:
                            continue
                        rows.append({
                            "id": sid,
                            "name": row.get("name") or sid,
                            "EZ": _num(row.get("EZ")),
                            "HD": _num(row.get("HD")),
                            "IN": _num(row.get("IN")),
                            "AT": _num(row.get("AT")),
                        })
            except (OSError, csv.Error, KeyError):
                # 缓存坏了就退回内置表，不要让整个程序起不来
                if path == CACHE_CSV:
                    return _load_builtin()
                raise
        # 缓存读出来一首都没有，八成是文件被改坏了，同样退回内置表
        if path == CACHE_CSV and not rows:
            return _load_builtin()
        _songs = rows
    return _songs


def _load_builtin() -> list[dict]:
    global _songs, _source
    _source = "builtin"
    rows: list[dict] = []
    if os.path.exists(_CSV):
        with open(_CSV, encoding="utf-8-sig") as f:
            for row in csv.DictReader(f):
                sid = (row.get("id") or "").strip()
                if not sid:
                    continue
                rows.append({
                    "id": sid,
                    "name": row.get("name") or sid,
                    "EZ": _num(row.get("EZ")),
                    "HD": _num(row.get("HD")),
                    "IN": _num(row.get("IN")),
                    "AT": _num(row.get("AT")),
                })
    _songs = rows
    return _songs


def _num(v):
    try:
        return float(v)
    except (TypeError, ValueError):
        return None


def index() -> dict[str, dict]:
    global _index
    if _index is None:
        _index = {s["id"]: s for s in songs()}
    return _index


def normalize(name: str) -> str:
    """存档里的曲目名通常带 ".0" 后缀。"""
    return name[:-2] if name.endswith(".0") else name


def lookup(name: str) -> dict | None:
    return index().get(normalize(name))


def constant(song_id: str, diff: str) -> float | None:
    s = index().get(song_id)
    if not s:
        return None
    return s.get(diff)


def song_rks(acc: float, const: float | None) -> float:
    if const is None or acc is None:
        return 0.0
    if acc < 70:
        return 0.0
    ratio = (acc - 55) / 45
    return const * ratio * ratio


def compute_rks(records: list[dict]) -> float:
    values: list[float] = []
    phi_best = 0.0
    for rec in records:
        sid = normalize(rec.get("name", ""))
        for diff, lv in (rec.get("levels") or {}).items():
            if diff == "Legacy":
                continue
            c = constant(sid, diff)
            if c is None:
                continue
            r = song_rks(float(lv.get("acc", 0)), c)
            values.append(r)
            if float(lv.get("acc", 0)) >= 100.0:
                phi_best = max(phi_best, r)
    values.sort(reverse=True)
    top = sum(values[:19])
    # 官方公式：(Φ + Best19 之和) / 20，不足 19 首时缺位按 0 计
    return (phi_best + top) / 20


def stats(records: list[dict]) -> dict:
    total = 0
    phi = 0
    fc = 0
    ap = 0
    for rec in records:
        fc_mask = int(rec.get("fc", 0))
        for i, diff in enumerate(DIFFS):
            lv = (rec.get("levels") or {}).get(diff)
            if lv is None:
                continue
            total += 1
            acc = float(lv.get("acc", 0))
            is_fc = bool((fc_mask >> i) & 1)
            if acc >= 100.0:
                phi += 1
            if is_fc:
                fc += 1
                if acc >= 100.0:
                    ap += 1
    return {"charts": total, "phi": phi, "fc": fc, "ap": ap}


_CHAPTERS = os.path.join(_DATA, "chapters.json")
_chapters: list[dict] | None = None


def chapters() -> list[dict]:
    """章节 -> 曲目映射（来自社区整理的 chapters.json）。"""
    global _chapters
    if _chapters is None:
        try:
            with open(_CHAPTERS, encoding="utf-8") as f:
                _chapters = json.load(f)
        except (OSError, ValueError):
            _chapters = []
    return _chapters
