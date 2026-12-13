"""成绩表的 CSV 导入 / 导出。

给「在 Excel 里批量改」留一条路：导出后随便改，改完再导回来。

列名固定为 ``song_id`` + 每个难度的 ``score`` / ``acc`` / ``fc``。
导入时**空单元格表示「这一项不动」**，所以可以只填想改的格子。
"""

from __future__ import annotations

import csv
import io
from typing import Any

from . import meta
from .model import DIFFS, SaveFile

HEADER = ["song_id", "song_name"] + [
    f"{d}_{k}" for d in DIFFS for k in ("score", "acc", "fc")
]

# Excel 打开 UTF-8 CSV 不加 BOM 会乱码
BOM = "\ufeff"

# 导出的 ACC 只有 4 位小数，回读差个 1e-6 属于正常，不能当成改动
ACC_EPS = 5e-5


def _fc_bit(rec: dict, diff: str) -> int:
    return (int(rec.get("fc", 0)) >> DIFFS.index(diff)) & 1


def records_to_csv(save: SaveFile) -> str:
    buf = io.StringIO()
    writer = csv.writer(buf, lineterminator="\r\n")
    writer.writerow(HEADER)

    for rec in save.records.get("records") or []:
        sid = str(rec.get("name") or "")
        info = meta.lookup(sid) or {}
        row: list[Any] = [sid, info.get("name") or meta.normalize(sid)]
        for diff in DIFFS:
            lv = (rec.get("levels") or {}).get(diff)
            if lv is None:
                row += ["", "", ""]
            else:
                row += [
                    int(lv.get("score", 0)),
                    f"{float(lv.get('acc', 0)):.4f}",
                    _fc_bit(rec, diff),
                ]
        writer.writerow(row)

    return BOM + buf.getvalue()


def _num(text: str) -> float:
    return float(text.strip())


def apply_csv(save: SaveFile, text: str) -> dict:
    """把 CSV 应用到存档对象上，返回 ``{updated, skipped, errors}``。

    只修改 CSV 里非空的格子；找不到的曲目记进 ``errors`` 但不中断。
    """
    if text.startswith(BOM):
        text = text[len(BOM):]

    reader = csv.DictReader(io.StringIO(text))
    missing = [c for c in ("song_id",) if c not in (reader.fieldnames or [])]
    if missing:
        return {"updated": 0, "skipped": 0,
                "errors": [f"CSV 缺少必需列：{', '.join(missing)}"]}

    index = {meta.normalize(str(rec.get("name") or "")): rec
             for rec in save.records.get("records") or []}

    updated = 0
    skipped = 0
    errors: list[str] = []

    for lineno, row in enumerate(reader, start=2):
        sid = (row.get("song_id") or "").strip()
        if not sid:
            skipped += 1
            continue

        rec = index.get(meta.normalize(sid))
        if rec is None:
            errors.append(f"第 {lineno} 行：存档里没有曲目 {sid}")
            continue

        changed = False
        for diff in DIFFS:
            raw_score = (row.get(f"{diff}_score") or "").strip()
            raw_acc = (row.get(f"{diff}_acc") or "").strip()
            raw_fc = (row.get(f"{diff}_fc") or "").strip()
            if not (raw_score or raw_acc or raw_fc):
                continue

            bit = 1 << DIFFS.index(diff)
            levels = rec.setdefault("levels", {})
            lv = levels.get(diff)
            created = lv is None
            if created:
                lv = {"score": 0, "acc": 0.0}
                levels[diff] = lv

            try:
                if raw_score:
                    val = max(0, min(1000000, int(_num(raw_score))))
                    if int(lv.get("score", 0)) != val:
                        lv["score"] = val
                        changed = True
                if raw_acc:
                    val = max(0.0, min(100.0, _num(raw_acc)))
                    # 导出的 ACC 只有 4 位小数，回读会差个 1e-6，别当成改动
                    if abs(float(lv.get("acc", 0)) - val) > ACC_EPS:
                        lv["acc"] = val
                        changed = True
            except ValueError:
                errors.append(f"第 {lineno} 行 {diff}：分数或 ACC 不是数字")
                if created:
                    levels.pop(diff, None)
                continue

            if raw_fc:
                want = raw_fc not in ("0", "false", "False", "否")
                has = bool((int(rec.get("fc", 0)) >> DIFFS.index(diff)) & 1)
                if want != has:
                    if want:
                        rec["fc"] = int(rec.get("fc", 0)) | bit
                    else:
                        rec["fc"] = int(rec.get("fc", 0)) & ~bit
                    changed = True

            if created:
                changed = True
            if changed:
                rec["unlock"] = int(rec.get("unlock", 0)) | bit

        if changed:
            updated += 1

    return {"updated": updated, "skipped": skipped, "errors": errors}
