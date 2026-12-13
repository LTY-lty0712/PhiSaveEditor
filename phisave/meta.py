"""曲目元数据与 RKS 计算。"""

from __future__ import annotations

import csv
import json
import os

DIFFS = ("EZ", "HD", "IN", "AT", "Legacy")

_HERE = os.path.dirname(os.path.abspath(__file__))
_CSV = os.path.join(os.path.dirname(_HERE), "data", "songs.csv")

_songs: list[dict] | None = None
_index: dict[str, dict] | None = None


def songs() -> list[dict]:
    global _songs
    if _songs is None:
        rows: list[dict] = []
        if os.path.exists(_CSV):
            with open(_CSV, encoding="utf-8") as f:
                for row in csv.DictReader(f):
                    rows.append({
                        "id": row["id"],
                        "name": row.get("name") or row["id"],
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


_CHAPTERS = os.path.join(os.path.dirname(_HERE), "data", "chapters.json")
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
