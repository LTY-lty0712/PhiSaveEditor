"""存档整体的解析、重建、无损往返与一致性检查。"""

import io
import zipfile

import pytest

from phisave.model import SaveFile, SaveFormatError, build_entry, parse_entry
from phisave.selftest import make_progress


def _entries(blob: bytes) -> dict:
    with zipfile.ZipFile(io.BytesIO(blob)) as zf:
        return {i.filename: zf.read(i.filename) for i in zf.infolist()}


# ---------------------------------------------------------------------------
# 基本载入
# ---------------------------------------------------------------------------

def test_demo_loads(demo_bytes):
    save = SaveFile.from_bytes(demo_bytes)
    assert set(save.entries) == {"gameKey", "gameProgress", "settings", "user", "gameRecord"}
    assert save.progress["_version"] == 6
    assert save.keys["_version"] == 3
    assert len(save.records["records"]) > 300


def test_not_a_zip_raises():
    with pytest.raises(SaveFormatError, match="ZIP"):
        SaveFile.from_bytes(b"this is definitely not a zip file")


def test_missing_entry_raises(demo_bytes):
    src = zipfile.ZipFile(io.BytesIO(demo_bytes))
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as dst:
        for info in src.infolist():
            if info.filename != "gameRecord":
                dst.writestr(info.filename, src.read(info.filename))
    with pytest.raises(SaveFormatError, match="缺少条目"):
        SaveFile.from_bytes(buf.getvalue())


# ---------------------------------------------------------------------------
# 重建：字节级一致 + ZIP 必须是 stored
# ---------------------------------------------------------------------------

def test_each_entry_byte_identical(demo_bytes):
    save = SaveFile.from_bytes(demo_bytes)
    before = _entries(demo_bytes)
    after = _entries(save.to_bytes())
    assert before.keys() == after.keys()
    for name in before:
        assert before[name] == after[name], f"{name} 重建后字节不一致"


def test_rebuilt_zip_is_stored(demo_bytes):
    """回归测试：deflate 会让 Phigros 卡死在同步界面，必须用 stored。"""
    save = SaveFile.from_bytes(demo_bytes)
    with zipfile.ZipFile(io.BytesIO(save.to_bytes())) as zf:
        for info in zf.infolist():
            assert info.compress_type == zipfile.ZIP_STORED, info.filename
            assert info.compress_size == info.file_size, info.filename


def test_extra_zip_entry_preserved(demo_bytes):
    """游戏以后新增的 ZIP 条目不能被丢掉。"""
    save = SaveFile.from_bytes(demo_bytes)
    save.extra_files.append(("futureEntry", b"\x01\x02\x03"))
    again = SaveFile.from_bytes(save.to_bytes())
    assert ("futureEntry", b"\x01\x02\x03") in again.extra_files


def test_unparsable_entry_preserved(demo_bytes):
    """解不开的条目原样保留，不能清空也不能重写。"""
    src = zipfile.ZipFile(io.BytesIO(demo_bytes))
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as dst:
        for info in src.infolist():
            raw = b"" if info.filename == "gameProgress" else src.read(info.filename)
            dst.writestr(info.filename, raw)

    broken = buf.getvalue()
    save = SaveFile.from_bytes(broken)
    assert "gameProgress" in save.raw_entries
    assert _entries(save.to_bytes())["gameProgress"] == b""


# ---------------------------------------------------------------------------
# 未知版本
# ---------------------------------------------------------------------------

def test_future_progress_version_keeps_tail():
    """比已知更高的版本用 v6 解析，剩余字节进 _extra 并在写回时追加。"""
    data = make_progress(6)
    data["_version"] = 7
    data["_extra"] = "deadbeef"
    blob = build_entry("gameProgress", data)

    got = parse_entry("gameProgress", blob)
    assert got["_version"] == 7
    assert got["_unsupported_version"] is True
    assert got["_extra"] == "deadbeef"
    # 再写一遍，尾部字节仍在
    assert build_entry("gameProgress", got) == blob


def test_old_progress_version_supported():
    for ver in range(1, 7):
        data = make_progress(ver)
        blob = build_entry("gameProgress", data)
        got = parse_entry("gameProgress", blob)
        assert got["_version"] == ver
        assert "_unsupported_version" not in got
        assert build_entry("gameProgress", got) == blob


# ---------------------------------------------------------------------------
# 修改字段
# ---------------------------------------------------------------------------

def test_modify_money_and_score(fresh_save):
    fresh_save.progress["money"] = [11, 22, 33, 44, 55]
    fresh_save.records["records"][0]["levels"]["EZ"]["score"] = 999999
    again = SaveFile.from_bytes(fresh_save.to_bytes())
    assert again.progress["money"] == [11, 22, 33, 44, 55]
    assert again.records["records"][0]["levels"]["EZ"]["score"] == 999999


def test_json_roundtrip(fresh_save):
    payload = fresh_save.to_json()
    assert payload["format"] == "phigros-save"
    restored = SaveFile().apply_json(payload)
    assert restored.progress["_version"] == fresh_save.progress["_version"]
    assert restored.to_bytes() == fresh_save.to_bytes()


def test_apply_json_skips_raw_entries(demo_bytes):
    """_raw 条目不能被 JSON 覆盖，否则坏档会被「修好」成空数据。"""
    src = zipfile.ZipFile(io.BytesIO(demo_bytes))
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as dst:
        for info in src.infolist():
            raw = b"" if info.filename == "settings" else src.read(info.filename)
            dst.writestr(info.filename, raw)

    save = SaveFile.from_bytes(buf.getvalue())
    payload = save.to_json()
    payload["entries"]["settings"]["_raw"] = ""   # 故意给个空
    save.apply_json(payload)
    assert "_raw" in save.entries["settings"]


# ---------------------------------------------------------------------------
# 一致性检查
# ---------------------------------------------------------------------------

def test_warning_chapter8_second_phase(fresh_save):
    p = fresh_save.progress
    p["chapter8UnlockBegin"] = True
    p["chapter8UnlockSecondPhase"] = False
    p["chapter8Passed"] = True
    assert any("第二阶段未解锁" in w for w in fresh_save.warnings())


def test_warning_chapter9_without_chapter8(fresh_save):
    p = fresh_save.progress
    p["chapter8Passed"] = False
    p["chapter9UnlockBegin"] = True
    assert any("第八章尚未通关" in w for w in fresh_save.warnings())


def test_warning_life_tier_out_of_range(fresh_save):
    fresh_save.progress["chapter9SecretChallengeLifeTier"] = 9
    assert any("生命档位" in w for w in fresh_save.warnings())


def test_warning_selected_tier_above_unlocked(fresh_save):
    p = fresh_save.progress
    p["chapter9SecretChallengeLifeTier"] = 1
    p["chapter9SecretChallengeSelectedLifeTier"] = 3
    assert any("高于已解锁档位" in w for w in fresh_save.warnings())


def _first_level(save: SaveFile) -> dict:
    """取一条真实存在的成绩（不同存档的首曲难度不一定齐全）。"""
    for rec in save.records["records"]:
        for diff, lv in (rec.get("levels") or {}).items():
            if diff != "Legacy":
                return lv
    raise AssertionError("存档里没有任何成绩")


def test_warning_score_out_of_range(fresh_save):
    _first_level(fresh_save)["score"] = 1000001
    assert any("超出合法范围" in w for w in fresh_save.warnings())


def test_clean_save_has_no_warning(fresh_save):
    _first_level(fresh_save)["score"] = 900000
    assert fresh_save.warnings() == []
