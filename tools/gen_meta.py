#!/usr/bin/env python3
"""把 phisave/data/songs.csv 编译成 C 静态数组（psmeta_data.c）。

这样单文件 exe 不需要带外部 CSV。
用法：python tools/gen_meta.py
"""
import csv
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "phisave", "data", "songs.csv")
DST = os.path.join(ROOT, "c", "src", "psmeta_data.c")


def esc(s: str) -> str:
    out = []
    for ch in s:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ord(ch) < 32:
            out.append("\\x%02x" % ord(ch))
        else:
            out.append(ch)
    return "".join(out)


def num(v: str) -> str:
    v = (v or "").strip()
    if not v:
        return "-1.0f"
    try:
        return f"{float(v):.1f}f"
    except ValueError:
        return "-1.0f"


rows = []
with open(SRC, encoding="utf-8", newline="") as f:
    for r in csv.DictReader(f):
        rows.append(r)

lines = [
    "/* psmeta_data.c - 由 tools/gen_meta.py 从 data/songs.csv 生成，请勿手改 */",
    '#include "psmeta.h"',
    "",
    f"const int PS_SONG_COUNT = {len(rows)};",
    "",
    "const ps_song PS_SONGS[] = {",
]
for r in rows:
    sid = esc(r.get("id", ""))
    name = esc(r.get("name", "") or r.get("id", ""))
    comp = esc(r.get("composer", "") or "")
    lines.append(
        f'    {{"{sid}", "{name}", "{comp}", '
        f'{{{num(r.get("EZ"))}, {num(r.get("HD"))}, {num(r.get("IN"))}, {num(r.get("AT"))}}}}},'
    )
lines.append("};")
lines.append("")

with open(DST, "w", encoding="utf-8", newline="\n") as f:
    f.write("\n".join(lines))

print(f"wrote {DST}  ({len(rows)} songs)")
