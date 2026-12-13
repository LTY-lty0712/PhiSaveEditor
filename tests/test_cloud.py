"""云端 summary 的编解码与重算。全部离线，不发任何请求。"""

import pytest

from phisave import cloud


def _summary(**kw):
    base = {
        "saveVersion": 81,
        "challenge": 486,
        "rks": 14.5,
        "gameVersion": 12,
        "avatar": "Geopelia",
        "EZ": [10, 2, 1],
        "HD": [20, 5, 3],
        "IN": [30, 7, 4],
        "AT": [4, 1, 1],
    }
    base.update(kw)
    return base


def test_summary_roundtrip():
    src = _summary()
    got = cloud.parse_summary(cloud.build_summary(src))
    assert got["saveVersion"] == src["saveVersion"]
    assert got["challenge"] == src["challenge"]
    assert got["rks"] == pytest.approx(src["rks"], abs=1e-4)
    assert got["gameVersion"] == src["gameVersion"]
    assert got["avatar"] == src["avatar"]
    for diff in ("EZ", "HD", "IN", "AT"):
        assert got[diff] == src[diff]


def test_summary_pads_short_arrays():
    got = cloud.parse_summary(cloud.build_summary(_summary(EZ=[1])))
    assert got["EZ"] == [1, 0, 0]


def test_summary_defaults_when_missing():
    got = cloud.parse_summary(cloud.build_summary({}))
    assert got["saveVersion"] == 81
    assert got["rks"] == 0
    assert got["avatar"] == ""


def test_rebuild_summary_keeps_version_fields(fresh_save):
    old = _summary(saveVersion=90, gameVersion=77)
    new = cloud.rebuild_summary(old, fresh_save)
    assert new["saveVersion"] == 90
    assert new["gameVersion"] == 77
    assert new["challenge"] == fresh_save.progress["challengeModeRank"]


def test_rebuild_summary_recomputes_rks(fresh_save):
    old = _summary(rks=0.0)
    new = cloud.rebuild_summary(old, fresh_save)
    assert new["rks"] > 0


def test_rebuild_summary_counts_charts(fresh_save):
    new = cloud.rebuild_summary(_summary(), fresh_save)
    total = sum(new[d][0] for d in ("EZ", "HD", "IN", "AT"))
    assert total > 0
    for diff in ("EZ", "HD", "IN", "AT"):
        played, fc, phi = new[diff]
        assert fc <= played
        assert phi <= played
