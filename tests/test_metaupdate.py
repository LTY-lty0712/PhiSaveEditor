"""曲库在线更新的测试：校验、缓存、回退、坏缓存兜底。"""

import csv
import io
import os

import pytest

from phisave import meta, metaupdate


@pytest.fixture()
def home(tmp_path, monkeypatch):
    """把缓存目录指到临时目录，避免污染真实的 ~/.phisave。"""
    monkeypatch.setattr(meta, "HOME", str(tmp_path))
    monkeypatch.setattr(meta, "CACHE_CSV", str(tmp_path / "songs.csv"))
    monkeypatch.setattr(meta, "CACHE_META", str(tmp_path / "songs.json"))
    meta.reload()
    yield tmp_path
    meta.reload()


def make_csv(rows=60, cols=("id", "name", "EZ", "HD", "IN", "AT")):
    buf = io.StringIO()
    w = csv.writer(buf)
    w.writerow(cols)
    for i in range(rows):
        rec = {"id": f"song{i}", "name": f"Song {i}", "EZ": "1.0",
               "HD": "7.0", "IN": "12.0", "AT": ""}
        w.writerow([rec.get(c, "") for c in cols])
    return buf.getvalue()


def write(path, text):
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(text)
    return str(path)


# --------------------------------------------------------------------------
# 校验
# --------------------------------------------------------------------------


def test_validate_ok():
    info = metaupdate.validate(make_csv())
    assert info["rows"] == 60
    assert "id" in info["columns"]


def test_validate_missing_column():
    text = make_csv(cols=("id", "name", "EZ", "HD"))
    with pytest.raises(metaupdate.MetaError, match="缺少必需的列"):
        metaupdate.validate(text)


def test_validate_too_few_rows():
    with pytest.raises(metaupdate.MetaError, match="不完整"):
        metaupdate.validate(make_csv(rows=10))


def test_validate_duplicate_id():
    text = make_csv(rows=60) + "song0,Dup,1,2,3,,\n"
    with pytest.raises(metaupdate.MetaError, match="重复的曲目 id"):
        metaupdate.validate(text)


def test_validate_non_numeric_constant():
    text = make_csv(rows=60).replace("12.0", "十二", 1)
    with pytest.raises(metaupdate.MetaError, match="定数不是数字"):
        metaupdate.validate(text)


def test_validate_ignores_blank_id():
    text = make_csv(rows=60) + ",,1,2,3,,\n"
    info = metaupdate.validate(text)
    assert info["rows"] == 60


# --------------------------------------------------------------------------
# 安装 / 回退
# --------------------------------------------------------------------------


def test_status_builtin_by_default(home):
    st = metaupdate.status()
    assert st["source"] == "builtin"
    assert st["rows"] > 0


def test_install_from_local_file(home):
    src = write(home / "in.csv", make_csv())
    info = metaupdate.install(src)

    assert info["rows"] == 60
    assert os.path.exists(meta.CACHE_CSV)
    assert os.path.exists(meta.CACHE_META)

    st = metaupdate.status()
    assert st["source"] == "cache"
    assert st["rows"] == 60
    assert st["installed_at"] > 0
    # 生效的曲库应该真的换成了导入的那份
    assert len(meta.songs()) == 60
    assert meta.source() == "cache"


def test_install_rejects_bad_file(home):
    src = write(home / "bad.csv", "id,name\n1,2\n")
    with pytest.raises(metaupdate.MetaError):
        metaupdate.install(src)
    # 失败不能留下半份缓存
    assert not os.path.exists(meta.CACHE_CSV)
    assert metaupdate.status()["source"] == "builtin"


def test_install_missing_file(home):
    with pytest.raises(metaupdate.MetaError, match="文件不存在"):
        metaupdate.install(str(home / "nope.csv"))


def test_reset(home):
    src = write(home / "in.csv", make_csv())
    metaupdate.install(src)
    assert metaupdate.reset() is True
    assert metaupdate.status()["source"] == "builtin"
    assert not os.path.exists(meta.CACHE_CSV)


def test_reset_when_nothing_to_reset(home):
    assert metaupdate.reset() is False


def test_corrupt_cache_falls_back(home):
    """缓存文件被改坏时退回内置表，而不是让整个程序崩掉。"""
    os.makedirs(str(home), exist_ok=True)
    write(home / "songs.csv", "这不是 csv\n")
    meta.reload()
    songs = meta.songs()
    assert len(songs) > 0
    assert meta.source() == "builtin"


def test_cache_prefers_over_builtin(home):
    src = write(home / "in.csv", make_csv(rows=80))
    metaupdate.install(src)
    assert len(meta.songs()) == 80
    assert meta.lookup("song0.0") is not None
    assert meta.constant("song0", "IN") == 12.0   # constant() 收的是已 normalize 的 id
