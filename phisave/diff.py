"""对比「当前存档」与「打开时的原始存档」，生成改动清单。

对应 C 版的 ``c/src/psdiff.c``。这里返回结构化数据而不是拼好的字符串，
方便网页端排版（C 版是直接画文本行）。

约定：
- 只比较本工具认识的字段，未知字段（``_extra``）不参与比较
- 浮点用 1e-9 容差，避免 float32 往返带来的假差异
- 成绩最多列出 20 条，其余合并成一条计数
"""

from __future__ import annotations

from typing import Any

from . import meta
from .model import SaveFile

RECORD_LIMIT = 20
# float32 只有 ~7 位有效数字：内存里的 0.9 打包再解出来是 0.8999999761，
# 用 1e-9 比较会把「没改过」的字段全判成改动。按相对误差放宽。
FLOAT_REL = 1e-6
FLOAT_ABS = 1e-6
ACC_ABS = 1e-4

# (字段名, 显示名, 类型)
PROGRESS_FIELDS = [
    ("isFirstRun", "首次运行标记", "bool"),
    ("legacyChapterFinished", "旧版章节已通关", "bool"),
    ("completed", "已通关章节", "str"),
    ("songUpdateInfo", "曲目更新批次", "int"),
    ("challengeModeRank", "课题分", "int"),
    ("unlockFlagOfSpasmodic", "Spasmodic 解锁", "bits"),
    ("unlockFlagOfIgallta", "Igallta 解锁", "bits"),
    ("unlockFlagOfRrharil", "Rrhar'il 解锁", "bits"),
    ("flagOfSongRecordKey", "单曲解锁位", "bits"),
    ("randomVersionUnlocked", "Random 解锁", "bits"),
    ("chapter8UnlockBegin", "第八章 · 已入场", "bool"),
    ("chapter8UnlockSecondPhase", "第八章 · 第二阶段", "bool"),
    ("chapter8Passed", "第八章 · 已通关", "bool"),
    ("chapter8SongUnlocked", "第八章 · 曲目解锁位", "bits"),
    ("chapter9UnlockBegin", "第九章 · 已入场", "bool"),
    ("chapter9SecretChallengePendingLifeUnlock", "第九章 · 待解锁档位", "bool"),
    ("chapter9SongUnlocked", "第九章 · 曲目解锁位", "bits"),
    ("chapter9SecretChallengeLifeTier", "第九章 · 生命档位", "int"),
    ("chapter9SecretChallengeSelectedLifeTier", "第九章 · 选用档位", "int"),
    ("chapter9SecretPassword", "第九章 · 密码", "str"),
    ("chapter9Phase2SongUnlocked", "第九章里层 · 曲目解锁位", "bits"),
    ("chapter9Phase2Begin", "第九章里层 · 已入场", "bool"),
    ("chapter9Phase2Passed", "第九章里层 · 已通关", "bool"),
    ("c9BaselineChallengeReached", "第九章里层 · 基础挑战", "bool"),
    ("chapter9Phase2Step", "第九章里层 · 剧情阶段", "int"),
]

SETTINGS_FIELDS = [
    ("chordSupport", "和弦支持", "bool"),
    ("fcAPIndicator", "FC/AP 指示", "bool"),
    ("enableHitSound", "打击音效", "bool"),
    ("lowResolutionMode", "低分辨率", "bool"),
    ("deviceName", "设备名", "str"),
    ("bright", "亮度", "float"),
    ("musicVolume", "音乐音量", "float"),
    ("effectVolume", "音效音量", "float"),
    ("hitSoundVolume", "打击音音量", "float"),
    ("soundOffset", "音画偏移", "float"),
    ("noteScale", "按键缩放", "float"),
]

USER_FIELDS = [
    ("showPlayerId", "显示玩家 ID", "bool"),
    ("selfIntro", "签名", "str"),
    ("avatar", "头像", "str"),
    ("background", "背景", "str"),
]

MONEY_LABELS = ("货币 Data", "货币 1", "货币 2", "货币 3", "货币 4")


# ---------------------------------------------------------------------------
# 格式化
# ---------------------------------------------------------------------------

def _fmt(value: Any, kind: str) -> str:
    if kind == "bool":
        return "是" if value else "否"
    if kind == "bits":
        n = int(value or 0)
        return f"{n} (0b{n:b})" if n else "0"
    if kind == "float":
        return f"{float(value):.4f}"
    if kind == "str":
        return f"「{value if value is not None else ''}」"
    if value is None:
        return "—"
    return str(value)


def _same(a: Any, b: Any, kind: str) -> bool:
    if kind == "float":
        try:
            fa, fb = float(a or 0), float(b or 0)
        except (TypeError, ValueError):
            return a == b
        return abs(fa - fb) <= max(FLOAT_ABS, FLOAT_REL * max(abs(fa), abs(fb)))
    if kind == "bool":
        return bool(a) == bool(b)
    if kind == "str":
        return (a or "") == (b or "")
    return a == b


def _compare(out: list, base: dict, cur: dict, fields) -> None:
    for key, label, kind in fields:
        if key not in base and key not in cur:
            continue
        a, b = base.get(key), cur.get(key)
        if _same(a, b, kind):
            continue
        out.append({
            "label": label,
            "before": _fmt(a, kind),
            "after": _fmt(b, kind),
        })


# ---------------------------------------------------------------------------
# 各分组
# ---------------------------------------------------------------------------

def _diff_progress(base: SaveFile, cur: SaveFile) -> list:
    items: list = []
    _compare(items, base.progress, cur.progress, PROGRESS_FIELDS)

    money0 = list(base.progress.get("money") or [])
    money1 = list(cur.progress.get("money") or [])
    for i in range(max(len(money0), len(money1))):
        a = money0[i] if i < len(money0) else 0
        b = money1[i] if i < len(money1) else 0
        if a != b:
            label = MONEY_LABELS[i] if i < len(MONEY_LABELS) else f"货币 {i}"
            items.append({"label": label, "before": str(a), "after": str(b)})
    return items


def _diff_keys(base: SaveFile, cur: SaveFile) -> list:
    old = {k.get("name"): k for k in (base.keys.get("keyList") or [])}
    new = {k.get("name"): k for k in (cur.keys.get("keyList") or [])}

    type_changed = 0
    flag_changed = 0
    added = 0
    removed = 0

    for name, k1 in new.items():
        k0 = old.get(name)
        if k0 is None:
            added += 1
            continue
        if list(k0.get("type") or []) != list(k1.get("type") or []):
            type_changed += 1
        if list(k0.get("flags") or []) != list(k1.get("flags") or []):
            flag_changed += 1
    removed = sum(1 for name in old if name not in new)

    items = []
    if type_changed:
        items.append({"label": "Key 解锁状态", "before": "—",
                      "after": f"{type_changed} 个 Key 的类型位变化"})
    if flag_changed:
        items.append({"label": "Key flags", "before": "—",
                      "after": f"{flag_changed} 个 Key 的计数变化"})
    if added:
        items.append({"label": "Key 条目", "before": "—", "after": f"新增 {added} 个"})
    if removed:
        items.append({"label": "Key 条目", "before": f"{removed} 个", "after": "已移除"})
    return items


def _diff_records(base: SaveFile, cur: SaveFile) -> tuple[list, int]:
    recs0 = base.records.get("records") or []
    recs1 = cur.records.get("records") or []

    items: list = []
    changed = 0
    shown = 0

    def fmt(lv) -> str:
        return f"{int(lv.get('score', 0))} / {float(lv.get('acc', 0)):.2f}%"

    for r0, r1 in zip(recs0, recs1):
        if r0.get("name") != r1.get("name"):
            continue
        lv0 = r0.get("levels") or {}
        lv1 = r1.get("levels") or {}
        song = meta.normalize(str(r1.get("name") or ""))

        for diff in ("EZ", "HD", "IN", "AT", "Legacy"):
            a, b = lv0.get(diff), lv1.get(diff)
            if a is None and b is None:
                continue
            if a is not None and b is not None:
                score_same = int(a.get("score", 0)) == int(b.get("score", 0))
                acc_same = abs(float(a.get("acc", 0)) - float(b.get("acc", 0))) <= ACC_ABS
                if score_same and acc_same:
                    continue

            changed += 1
            if shown < RECORD_LIMIT:
                items.append({
                    "label": f"{song} [{diff}]",
                    "before": fmt(a) if a is not None else "未游玩",
                    "after": fmt(b) if b is not None else "已清除",
                })
                shown += 1

        if int(r0.get("fc", 0)) != int(r1.get("fc", 0)):
            changed += 1
            if shown < RECORD_LIMIT:
                items.append({
                    "label": f"{song} · FC 标记",
                    "before": _fc_text(int(r0.get("fc", 0))),
                    "after": _fc_text(int(r1.get("fc", 0))),
                })
                shown += 1

    # 新增的记录（曲库里之前没玩过的歌）追加在末尾；删除则倒着数
    if len(recs1) > len(recs0):
        for r1 in recs1[len(recs0):]:
            changed += 1
            if shown < RECORD_LIMIT:
                song = meta.normalize(str(r1.get("name") or ""))
                lv1 = r1.get("levels") or {}
                detail = " · ".join(
                    f"{d} {fmt(lv1[d])}"
                    for d in ("EZ", "HD", "IN", "AT", "Legacy") if d in lv1
                )
                items.append({
                    "label": f"{song} · 新增记录",
                    "before": "—",
                    "after": detail or "空记录",
                })
                shown += 1
    elif len(recs1) < len(recs0):
        removed = len(recs0) - len(recs1)
        changed += removed
        if shown < RECORD_LIMIT:
            items.append({"label": "成绩记录", "before": f"{removed} 条", "after": "已移除"})
            shown += 1

    return items, changed


def _fc_text(v: int) -> str:
    from .model import DIFFS

    marks = [DIFFS[i] for i in range(len(DIFFS)) if (v >> i) & 1]
    return "+".join(marks) if marks else "无"


# ---------------------------------------------------------------------------
# 入口
# ---------------------------------------------------------------------------

def diff_saves(base: SaveFile, cur: SaveFile) -> dict:
    """返回 ``{total, groups, rks}``；``groups`` 里只保留有改动的分组。"""
    groups = []

    progress = _diff_progress(base, cur)
    if progress:
        groups.append({"id": "progress", "title": "剧情与进度", "items": progress})

    keys = _diff_keys(base, cur)
    if keys:
        groups.append({"id": "keys", "title": "收藏与 Key", "items": keys})

    records, rec_total = _diff_records(base, cur)
    if rec_total:
        if rec_total > len(records):
            records.append({
                "label": "……",
                "before": "—",
                "after": f"另有 {rec_total - len(records)} 条成绩改动未列出",
            })
        groups.append({"id": "records", "title": f"成绩记录（{rec_total} 处）",
                       "items": records})

    settings: list = []
    _compare(settings, base.settings, cur.settings, SETTINGS_FIELDS)
    if settings:
        groups.append({"id": "settings", "title": "游戏设置", "items": settings})

    user: list = []
    _compare(user, base.user, cur.user, USER_FIELDS)
    if user:
        groups.append({"id": "user", "title": "玩家资料", "items": user})

    rks_before = meta.compute_rks(base.records.get("records") or [])
    rks_after = meta.compute_rks(cur.records.get("records") or [])
    if abs(rks_before - rks_after) > 1e-6:
        groups.append({
            "id": "rks",
            "title": "RKS",
            "items": [{
                "label": "重算后的 RKS",
                "before": f"{rks_before:.4f}",
                "after": f"{rks_after:.4f}",
            }],
        })

    total = sum(len(g["items"]) for g in groups)
    return {
        "total": total,
        "groups": groups,
        "rks": {"before": round(rks_before, 4), "after": round(rks_after, 4)},
    }
