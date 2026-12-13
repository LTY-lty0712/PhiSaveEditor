"""从零构造一个测试用存档，并做「解析 → 重建 → 逐字节比对」自检。

用法：
    python3 -m phisave.selftest            # 跑全部自检
    python3 tools/make_demo.py out.dat     # 生成演示存档
"""

from __future__ import annotations

import csv
import os
import random

from .model import DIFFS, ENTRY_ORDER, SaveFile, build_entry, parse_entry

HERE = os.path.dirname(os.path.abspath(__file__))
CSV_PATH = os.path.join(HERE, "data", "songs.csv")


def load_songs() -> list[dict]:
    if not os.path.exists(CSV_PATH):
        return []
    rows = []
    with open(CSV_PATH, encoding="utf-8") as f:
        for row in csv.DictReader(f):
            rows.append(row)
    return rows


def make_progress(version: int = 6, rng: random.Random | None = None) -> dict:
    rng = rng or random.Random(7)
    p = {
        "_version": version,
        "isFirstRun": False,
        "legacyChapterFinished": True,
        "alreadyShowCollectionTip": True,
        "alreadyShowAutoUnlockINTip": True,
        "completed": "1,2,3,4,5,6,7,8",
        "songUpdateInfo": 12,
        "challengeModeRank": 486,
        "money": [1024, 512, 233, 19, 3],
        "unlockFlagOfSpasmodic": 15,
        "unlockFlagOfIgallta": 15,
        "unlockFlagOfRrharil": 15,
        "flagOfSongRecordKey": 255,
        "randomVersionUnlocked": 63,
        "chapter8UnlockBegin": True,
        "chapter8UnlockSecondPhase": True,
        "chapter8Passed": True,
        "chapter8SongUnlocked": 63,
        "flagOfSongRecordKeyTakumi": 7,
        "chapter9UnlockBegin": True,
        "chapter9SecretChallengePendingLifeUnlock": True,
        "chapter9SongUnlocked": 63,
        "chapter9SecretChallengeLifeTier": 4,
        "chapter9SecretChallengeSelectedLifeTier": 2,
        "chapter9SecretPassword": "0",
        "chapter9Phase2SongUnlocked": 63,
        "chapter9Phase2Begin": True,
        "chapter9Phase2Passed": True,
        "c9BaselineChallengeReached": True,
        "chapter9Phase2Step": 4,
    }
    return p


def make_keys(songs: list[dict], rng: random.Random) -> dict:
    keys = []
    for row in songs:
        sid = row["id"]
        types = [rng.randint(0, 1) for _ in range(5)]
        types[1] = 0 if rng.random() < 0.4 else 1
        flags = [rng.randint(0, 3) for _ in range(sum(types))]
        keys.append({"name": sid, "type": types, "flags": flags})
    return {
        "_version": 3,
        "keyList": keys,
        "lanotaReadKeys": 63,
        "camelliaReadKey": True,
        "sideStory4BeginReadKey": 1,
        "oldScoreClearedV390": 0,
    }


def make_records(songs: list[dict], rng: random.Random) -> dict:
    recs = []
    for row in songs:
        levels = {}
        unlock = 0
        fc = 0
        for i, diff in enumerate(DIFFS[:4]):
            const = row.get(diff) or ""
            if not const:
                continue
            if rng.random() < 0.25:
                continue
            unlock |= 1 << i
            score = rng.randint(400000, 1000000)
            acc = round(min(100.0, max(0.0, 55 + 45 * ((score / 1000000) ** 0.5))), 4)
            levels[diff] = {"score": score, "acc": acc}
            if rng.random() < 0.4:
                fc |= 1 << i
        if not levels:
            continue
        recs.append({"name": row["id"] + ".0", "unlock": unlock, "fc": fc, "levels": levels, "_extra": ""})
    return {"_version": 1, "records": recs}


def make_save(seed: int = 7) -> SaveFile:
    rng = random.Random(seed)
    songs = load_songs()
    if not songs:
        songs = [{"id": f"Test.Song{i}", "EZ": "3.0", "HD": "8.0", "IN": "12.0"} for i in range(40)]
    save = SaveFile()
    save.entries["gameProgress"] = make_progress(6, rng)
    save.entries["gameKey"] = make_keys(songs, rng)
    save.entries["gameRecord"] = make_records(songs, rng)
    save.entries["settings"] = {
        "_version": 1,
        "chordSupport": True,
        "fcAPIndicator": True,
        "enableHitSound": True,
        "lowResolutionMode": False,
        "deviceName": "Phigros Save Editor",
        "bright": 0.85,
        "musicVolume": 0.9,
        "effectVolume": 0.9,
        "hitSoundVolume": 0.7,
        "soundOffset": 0.02,
        "noteScale": 1.0,
    }
    save.entries["user"] = {
        "_version": 1,
        "showPlayerId": True,
        "selfIntro": "存档编辑器测试",
        "avatar": "Geopelia",
        "background": "",
    }
    return save


# ---------------------------------------------------------------------------
# 自检
# ---------------------------------------------------------------------------

def check_roundtrip() -> list[str]:
    errors = []
    # 1) 每个条目：明文 -> 解析 -> 重建 -> 明文应完全一致
    for ver in range(1, 7):
        p = make_progress(ver)
        blob = build_entry("gameProgress", p)
        again = parse_entry("gameProgress", blob)
        blob2 = build_entry("gameProgress", again)
        if blob != blob2:
            errors.append(f"gameProgress v{ver} 重建不一致")
        if again["_version"] != ver:
            errors.append(f"gameProgress v{ver} 版本号丢失")

    for ver in (1, 2, 3):
        k = make_keys([{"id": "A.B"}], random.Random(1))
        k["_version"] = ver
        blob = build_entry("gameKey", k)
        again = parse_entry("gameKey", blob)
        if build_entry("gameKey", again) != blob:
            errors.append(f"gameKey v{ver} 重建不一致")

    save = make_save()
    data = save.to_bytes()
    rt = SaveFile.from_bytes(data)
    if rt.to_bytes() != data:
        errors.append("整包 ZIP 重建不一致")

    def canon(o):
        # float32 精度会带来 ~1e-7 的差异，统一按 5 位小数比较
        import json as _json
        return _json.loads(_json.dumps(o, sort_keys=True, default=str), parse_float=lambda s: round(float(s), 5))

    if canon(rt.to_json()) != canon(save.to_json()):
        errors.append("JSON 结构往返不一致")

    # 2) 修改字段后仍然可以正常解析
    rt.progress["money"] = [1, 2, 3, 4, 5]
    rt.progress["chapter9Phase2Step"] = 0
    rt.records["records"][0]["levels"]["EZ"]["score"] = 999999
    data2 = rt.to_bytes()
    rt2 = SaveFile.from_bytes(data2)
    if rt2.progress["money"] != [1, 2, 3, 4, 5]:
        errors.append("修改货币后读取失败")
    if rt2.records["records"][0]["levels"]["EZ"]["score"] != 999999:
        errors.append("修改分数后读取失败")
    return errors


def check_bit_packing() -> list[str]:
    """布尔与后续字节的对齐（含 4 个 bool + string 的经典情形）。"""
    errors = []
    s = {
        "_version": 1,
        "chordSupport": True,
        "fcAPIndicator": False,
        "enableHitSound": True,
        "lowResolutionMode": False,
        "deviceName": "X",
        "bright": 1.0,
        "musicVolume": 1.0,
        "effectVolume": 1.0,
        "hitSoundVolume": 1.0,
        "soundOffset": 0.0,
        "noteScale": 1.0,
    }
    blob = build_entry("settings", s)
    # 1 字节布尔组 (0b101) + "X" (2 字节) + 6*4 浮点
    expect_len = 1 + 32  # 27 字节明文经 PKCS#7 补到 32 字节
    if len(blob) != expect_len:
        errors.append(f"settings 长度异常: {len(blob)} != {expect_len}")
    got = parse_entry("settings", blob)
    if got["chordSupport"] is not True or got["fcAPIndicator"] is not False:
        errors.append("settings 布尔位解析错误")
    return errors


if __name__ == "__main__":
    from .console import setup_utf8

    setup_utf8()
    errs = check_bit_packing() + check_roundtrip()
    if errs:
        print("自检失败：")
        for e in errs:
            print(" -", e)
        raise SystemExit(1)
    print("自检通过：格式解析 / 重建 / 修改 全部一致")
