"""曲库、定数与 RKS 计算。"""

import pytest

from phisave import meta


def test_songs_loaded():
    songs = meta.songs()
    assert len(songs) > 300
    first = songs[0]
    assert {"id", "name", "EZ", "HD", "IN", "AT"} <= set(first)


def test_chapters_loaded():
    chapters = meta.chapters()
    assert chapters
    assert any(ch.get("songs") for ch in chapters)


def test_normalize_strips_dot_zero():
    assert meta.normalize("Spasmodic.0") == "Spasmodic"
    assert meta.normalize("Spasmodic") == "Spasmodic"
    assert meta.normalize("A.0.0") == "A.0"


def test_constant_lookup():
    song = meta.songs()[0]
    assert meta.constant(song["id"], "IN") == song["IN"]
    assert meta.constant("__not_a_song__", "IN") is None


def test_song_rks_floor_at_70():
    assert meta.song_rks(69.99, 15.0) == 0.0
    assert meta.song_rks(70.0, 15.0) == pytest.approx(15.0 * (15 / 45) ** 2)


def test_song_rks_perfect_is_constant():
    assert meta.song_rks(100.0, 15.0) == pytest.approx(15.0)


def test_song_rks_unknown_constant_is_zero():
    assert meta.song_rks(100.0, None) == 0.0


def test_compute_rks_demo(demo_save):
    rks = meta.compute_rks(demo_save.records["records"])
    assert rks == pytest.approx(14.5146, abs=5e-4)


def test_compute_rks_empty():
    assert meta.compute_rks([]) == 0.0


def test_stats_counts_phi_and_fc(demo_save):
    st = meta.stats(demo_save.records["records"])
    assert st["charts"] > 0
    assert st["phi"] + st["fc"] <= st["charts"]
