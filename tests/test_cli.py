"""命令行子命令。"""

import json
import shutil

import pytest

from phisave import cli
from phisave._version import __version__


def test_version_flag(capsys):
    with pytest.raises(SystemExit) as exc:
        cli.main(["--version"])
    assert exc.value.code == 0
    assert __version__ in capsys.readouterr().out


def test_info(demo_path, capsys):
    cli.main(["info", demo_path])
    out = capsys.readouterr().out
    assert "RKS" in out
    assert "gameProgress" in out


def test_set_writes_new_file(demo_path, tmp_path, capsys):
    out_file = tmp_path / "out.dat"
    cli.main(["set", demo_path, "gameProgress.money.0=999", "-o", str(out_file)])
    assert out_file.exists()

    from phisave.model import SaveFile
    assert SaveFile.from_file(str(out_file)).progress["money"][0] == 999


def test_dump_and_apply(demo_path, tmp_path):
    from phisave.model import SaveFile

    js = tmp_path / "save.json"
    out = tmp_path / "applied.dat"
    cli.main(["dump", demo_path, "-o", str(js)])
    payload = json.loads(js.read_text(encoding="utf-8"))
    assert payload["format"] == "phigros-save"

    payload["entries"]["gameProgress"]["money"] = [1, 2, 3, 4, 5]
    js.write_text(json.dumps(payload, ensure_ascii=False), encoding="utf-8")

    cli.main(["apply", demo_path, str(js), "-o", str(out)])
    assert SaveFile.from_file(str(out)).progress["money"] == [1, 2, 3, 4, 5]


def test_unlock_chapter8(demo_path, tmp_path):
    from phisave.model import SaveFile

    src = tmp_path / "in.dat"
    shutil.copyfile(demo_path, src)
    cli.main(["unlock", str(src), "--chapter8"])

    p = SaveFile.from_file(str(src)).progress
    assert p["chapter8UnlockBegin"] is True
    assert p["chapter8UnlockSecondPhase"] is True
    assert p["chapter8Passed"] is True
    assert p["chapter8SongUnlocked"] == 0b111111


def test_missing_file_exits(demo_path):
    with pytest.raises(SystemExit):
        cli.main(["info", "no_such_file.dat"])
