"""成绩表 CSV 导入导出。"""

import csv
import io

from phisave import csvio
from phisave.model import SaveFile


def _rows(text: str) -> list:
    if text.startswith(csvio.BOM):
        text = text[len(csvio.BOM):]
    return list(csv.DictReader(io.StringIO(text)))


def test_export_has_bom_and_header(fresh_save):
    text = csvio.records_to_csv(fresh_save)
    assert text.startswith(csvio.BOM)
    assert text.splitlines()[0].lstrip(csvio.BOM).startswith("song_id,song_name")
    for diff in ("EZ", "HD", "IN", "AT"):
        assert f"{diff}_score" in text


def test_export_one_row_per_record(fresh_save):
    rows = _rows(csvio.records_to_csv(fresh_save))
    assert len(rows) == len(fresh_save.records["records"])


def test_export_then_import_is_noop(fresh_save):
    before = fresh_save.to_bytes()
    text = csvio.records_to_csv(fresh_save)
    result = csvio.apply_csv(fresh_save, text)
    assert result["errors"] == []
    # 原样导回不该被算成改动
    assert result["updated"] == 0
    # 数值原样写回，字节应当完全一致
    assert fresh_save.to_bytes() == before


def test_import_updates_score_and_acc(fresh_save):
    text = csvio.records_to_csv(fresh_save)
    rows = _rows(text)
    target = rows[0]["song_id"]
    rows[0]["IN_score"] = "888888"
    rows[0]["IN_acc"] = "98.7654"

    buf = io.StringIO()
    writer = csv.DictWriter(buf, fieldnames=list(rows[0].keys()), lineterminator="\r\n")
    writer.writeheader()
    writer.writerows(rows)

    result = csvio.apply_csv(fresh_save, buf.getvalue())
    assert result["updated"] == 1
    rec = next(r for r in fresh_save.records["records"] if r["name"] == target)
    assert rec["levels"]["IN"]["score"] == 888888
    assert abs(rec["levels"]["IN"]["acc"] - 98.7654) < 1e-4


def test_import_empty_cells_do_not_touch(fresh_save):
    rec = fresh_save.records["records"][0]
    rec["levels"]["IN"] = {"score": 500000, "acc": 90.0}

    text = f"song_id,song_name,IN_score,IN_acc,IN_fc\r\n{rec['name']},x,,\r\n"
    result = csvio.apply_csv(fresh_save, text)
    assert result["updated"] == 0
    assert rec["levels"]["IN"]["score"] == 500000


def test_import_creates_missing_level(fresh_save):
    rec = fresh_save.records["records"][0]
    rec["levels"].pop("AT", None)

    text = f"song_id,AT_score,AT_acc\r\n{rec['name']},123456,80.5\r\n"
    csvio.apply_csv(fresh_save, text)
    assert rec["levels"]["AT"]["score"] == 123456
    assert (int(rec["unlock"]) >> 3) & 1


def test_import_fc_flag(fresh_save):
    rec = fresh_save.records["records"][0]
    text = f"song_id,IN_fc\r\n{rec['name']},1\r\n"
    csvio.apply_csv(fresh_save, text)
    assert (int(rec["fc"]) >> 2) & 1

    text = f"song_id,IN_fc\r\n{rec['name']},0\r\n"
    csvio.apply_csv(fresh_save, text)
    assert not ((int(rec["fc"]) >> 2) & 1)


def test_import_clamps_out_of_range(fresh_save):
    rec = fresh_save.records["records"][0]
    text = f"song_id,IN_score,IN_acc\r\n{rec['name']},9999999,150\r\n"
    csvio.apply_csv(fresh_save, text)
    assert rec["levels"]["IN"]["score"] == 1000000
    assert rec["levels"]["IN"]["acc"] == 100.0


def test_import_unknown_song_reports_error(fresh_save):
    text = "song_id,IN_score\r\n__not_a_song__,100000\r\n"
    result = csvio.apply_csv(fresh_save, text)
    assert result["updated"] == 0
    assert any("__not_a_song__" in e for e in result["errors"])


def test_import_bad_number_reports_error(fresh_save):
    rec = fresh_save.records["records"][0]
    text = f"song_id,IN_score\r\n{rec['name']},abc\r\n"
    result = csvio.apply_csv(fresh_save, text)
    assert any("不是数字" in e for e in result["errors"])


def test_import_missing_song_id_column(fresh_save):
    result = csvio.apply_csv(fresh_save, "name,IN_score\r\nx,1\r\n")
    assert result["errors"]
    assert "song_id" in result["errors"][0]


def test_import_blank_rows_skipped(fresh_save):
    text = "song_id,IN_score\r\n,123\r\n"
    result = csvio.apply_csv(fresh_save, text)
    assert result["skipped"] == 1


def test_export_after_import_still_parses(fresh_save):
    rec = fresh_save.records["records"][0]
    csvio.apply_csv(fresh_save, f"song_id,IN_score\r\n{rec['name']},777777\r\n")
    again = SaveFile.from_bytes(fresh_save.to_bytes())
    assert again.records["records"][0]["levels"]["IN"]["score"] == 777777
