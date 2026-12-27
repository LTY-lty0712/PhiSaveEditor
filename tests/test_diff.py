"""改动预览：当前存档与原始存档的差异清单。"""

from phisave.diff import diff_saves
from phisave.model import SaveFile


def _labels(result) -> list:
    return [i["label"] for g in result["groups"] for i in g["items"]]


def test_no_change(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    result = diff_saves(base, fresh_save)
    assert result["total"] == 0
    assert result["groups"] == []
    assert result["rks"]["before"] == result["rks"]["after"]


def test_money_change(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    fresh_save.progress["money"] = [9, 9, 9, 9, 9]
    result = diff_saves(base, fresh_save)
    labels = _labels(result)
    assert "货币 Data" in labels
    item = next(i for i in result["groups"][0]["items"] if i["label"] == "货币 Data")
    assert item["after"] == "9"


def test_progress_bool_change(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    fresh_save.progress["chapter8Passed"] = not base.progress["chapter8Passed"]
    result = diff_saves(base, fresh_save)
    item = next(i for i in result["groups"][0]["items"] if "已通关" in i["label"])
    assert item["before"] in ("是", "否")
    assert item["after"] in ("是", "否")
    assert item["before"] != item["after"]


def test_bits_show_binary(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    fresh_save.progress["chapter8SongUnlocked"] = 0b101010
    result = diff_saves(base, fresh_save)
    item = next(i for i in result["groups"][0]["items"] if "曲目解锁位" in i["label"])
    assert "0b101010" in item["after"]


def test_score_change(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    lv = next(
        lv for rec in fresh_save.records["records"]
        for d, lv in (rec.get("levels") or {}).items() if d != "Legacy"
    )
    lv["score"] = 123456
    result = diff_saves(base, fresh_save)
    rec_group = next(g for g in result["groups"] if g["id"] == "records")
    assert any("123456" in i["after"] for i in rec_group["items"])


def test_fc_change_reported(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    rec = fresh_save.records["records"][0]
    rec["fc"] = rec.get("fc", 0) ^ 0b0001
    result = diff_saves(base, fresh_save)
    assert any("FC 标记" in label for label in _labels(result))


def test_settings_float_change(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    fresh_save.settings["musicVolume"] = 0.25
    result = diff_saves(base, fresh_save)
    group = next(g for g in result["groups"] if g["id"] == "settings")
    item = next(i for i in group["items"] if i["label"] == "音乐音量")
    assert item["after"] == "0.2500"


def test_user_string_change(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    fresh_save.user["selfIntro"] = "改过了"
    result = diff_saves(base, fresh_save)
    group = next(g for g in result["groups"] if g["id"] == "user")
    assert group["items"][0]["after"] == "「改过了」"


def test_key_type_change(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    key = fresh_save.keys["keyList"][0]
    key["type"][0] = 0 if key["type"][0] else 1
    result = diff_saves(base, fresh_save)
    assert any("Key 解锁状态" in i["label"] for g in result["groups"] for i in g["items"])


def test_rks_change(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    rec = fresh_save.records["records"][0]
    lv = next(iter((rec.get("levels") or {}).values()), None)
    if lv is None:
        return
    lv["acc"] = 100.0
    lv["score"] = 1000000
    result = diff_saves(base, fresh_save)
    assert result["rks"]["after"] != result["rks"]["before"]


def test_total_matches_items(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    fresh_save.progress["money"] = [1, 2, 3, 4, 5]
    fresh_save.user["avatar"] = "Another"
    result = diff_saves(base, fresh_save)
    assert result["total"] == sum(len(g["items"]) for g in result["groups"])
    assert result["total"] >= 2


def test_new_record_reported(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    fresh_save.records["records"].append({
        "name": "NewSong.Test.0", "unlock": 1, "fc": 0,
        "levels": {"EZ": {"score": 888888, "acc": 88.8}}, "_extra": "",
    })
    result = diff_saves(base, fresh_save)
    group = next(g for g in result["groups"] if g["id"] == "records")
    item = next(i for i in group["items"] if "新增记录" in i["label"])
    assert "NewSong.Test" in item["label"]
    assert "888888" in item["after"]


def test_level_added_and_removed_reported(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    rec = next((r for r in fresh_save.records["records"]
                if "EZ" not in (r.get("levels") or {})), None)
    if rec is None:
        return
    rec.setdefault("levels", {})["EZ"] = {"score": 777777, "acc": 77.7}
    removed = False
    for rec2 in fresh_save.records["records"]:
        if rec2 is rec:
            continue
        for d in list((rec2.get("levels") or {}).keys()):
            if d != "EZ":
                del rec2["levels"][d]
                removed = True
                break
        if removed:
            break
    result = diff_saves(base, fresh_save)
    group = next(g for g in result["groups"] if g["id"] == "records")
    assert any("777777" in i["after"] and i["before"] == "未游玩" for i in group["items"])
    assert any(i["after"] == "已清除" for i in group["items"])


def test_removed_record_reported(fresh_save):
    base = SaveFile.from_bytes(fresh_save.to_bytes())
    fresh_save.records["records"].pop()
    result = diff_saves(base, fresh_save)
    group = next(g for g in result["groups"] if g["id"] == "records")
    assert any(i["after"] == "已移除" for i in group["items"])
