"""本地 HTTP 服务：静态资源、令牌校验、打开 / 打包接口。"""

from __future__ import annotations

import io
import json
import urllib.error
import urllib.request
import zipfile

import pytest

from phisave._version import __version__


def _get(url: str):
    with urllib.request.urlopen(url, timeout=10) as resp:
        return resp.status, resp.read()


def _post(url: str, body: bytes, token: str | None = None, headers: dict | None = None):
    hdrs = {"Content-Type": "application/json"}
    if token:
        hdrs["X-PhiSave-Token"] = token
    hdrs.update(headers or {})
    req = urllib.request.Request(url, data=body, headers=hdrs, method="POST")
    try:
        with urllib.request.urlopen(req, timeout=10) as resp:
            return resp.status, resp.read()
    except urllib.error.HTTPError as exc:
        return exc.code, exc.read()


def test_health(http_server):
    base, _ = http_server
    status, body = _get(base + "/api/health")
    assert status == 200
    assert json.loads(body)["ok"] is True


def test_config_exposes_token_and_version(http_server):
    base, token = http_server
    status, body = _get(base + "/api/config")
    data = json.loads(body)
    assert status == 200
    assert data["token"] == token
    assert data["version"] == __version__
    # 桌面端不是移动端模式
    assert data["mobile"] is False


def test_mobile_server_reports_mobile_flag(mobile_server):
    base, token = mobile_server
    data = json.loads(_get(base + "/api/config")[1])
    assert data["token"] == token
    assert data["mobile"] is True


def test_create_server_marks_mobile_attribute():
    from phisave import server

    plain = server.create_server(0)
    mob = server.create_server(0, mobile=True)
    try:
        assert plain.phisave_mobile is False
        assert mob.phisave_mobile is True
    finally:
        plain.server_close()
        mob.server_close()


def test_gui_cli_accepts_mobile_flag():
    import contextlib
    import io

    from phisave import cli

    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        with pytest.raises(SystemExit):
            cli.main(["gui", "--help"])
    assert "--mobile" in buf.getvalue()


def test_songs_endpoint(http_server):
    base, _ = http_server
    data = json.loads(_get(base + "/api/songs")[1])
    assert len(data["songs"]) > 300
    assert data["chapters"]


def test_index_served(http_server):
    base, _ = http_server
    status, body = _get(base + "/")
    assert status == 200
    assert b"PhiSave" in body


def test_static_path_traversal_blocked(http_server):
    base, _ = http_server
    with pytest.raises(urllib.error.HTTPError) as exc:
        _get(base + "/../phisave/server.py")
    assert exc.value.code == 404


def test_post_without_token_rejected(http_server):
    base, _ = http_server
    status, _ = _post(base + "/api/open", b"{}")
    assert status == 403


def test_post_with_wrong_token_rejected(http_server):
    base, _ = http_server
    status, _ = _post(base + "/api/open", b"{}", token="wrong")
    assert status == 403


def test_open_and_build_roundtrip(http_server, demo_bytes):
    base, token = http_server

    status, body = _post(base + "/api/open", demo_bytes, token=token,
                         headers={"X-Filename": "game_record.dat"})
    assert status == 200
    opened = json.loads(body)
    assert opened["filename"] == "game_record.dat"
    assert opened["size"] == len(demo_bytes)
    assert set(opened["save"]) == {"gameKey", "gameProgress", "settings", "user", "gameRecord"}

    sid = opened["sid"]
    entries = opened["save"]
    entries["gameProgress"]["money"] = [7, 7, 7, 7, 7]
    status, built = _post(base + "/api/build",
                          json.dumps({"sid": sid, "save": entries}).encode(), token=token)
    assert status == 200

    with zipfile.ZipFile(io.BytesIO(built)) as zf:
        assert {i.compress_type for i in zf.infolist()} == {zipfile.ZIP_STORED}


def test_build_keeps_unknown_zip_entry(http_server, demo_bytes):
    """回归测试：Web 路径也不能丢掉未知 ZIP 条目。"""
    base, token = http_server
    from phisave import server
    from phisave.model import SaveFile

    save = SaveFile.from_bytes(demo_bytes)
    save.extra_files.append(("futureEntry", b"\xaa\xbb"))
    sid = server._new_session({"save": save, "original": demo_bytes,
                               "name": "game_record.dat", "cloud": None})

    status, built = _post(base + "/api/build",
                          json.dumps({"sid": sid, "save": save.entries}).encode(), token=token)
    assert status == 200
    with zipfile.ZipFile(io.BytesIO(built)) as zf:
        assert "futureEntry" in zf.namelist()
        assert zf.read("futureEntry") == b"\xaa\xbb"


def test_revert_returns_original(http_server, demo_bytes):
    base, token = http_server
    status, body = _post(base + "/api/open", demo_bytes, token=token)
    sid = json.loads(body)["sid"]

    status, original = _post(base + "/api/revert", json.dumps({"sid": sid}).encode(), token=token)
    assert status == 200
    assert original == demo_bytes


def test_diff_empty_after_open(http_server, demo_bytes):
    base, token = http_server
    opened = json.loads(_post(base + "/api/open", demo_bytes, token=token)[1])
    body = json.dumps({"sid": opened["sid"], "save": opened["save"]}).encode()
    status, result = _post(base + "/api/diff", body, token=token)
    assert status == 200
    assert json.loads(result)["total"] == 0


def test_diff_reports_change(http_server, demo_bytes):
    base, token = http_server
    opened = json.loads(_post(base + "/api/open", demo_bytes, token=token)[1])
    sid = opened["sid"]

    # 模拟前端内存里的改动（不需要先 build）
    entries = json.loads(json.dumps(opened["save"]))
    entries["gameProgress"]["money"] = [7, 7, 7, 7, 7]

    status, body = _post(base + "/api/diff",
                         json.dumps({"sid": sid, "save": entries}).encode(), token=token)
    assert status == 200
    result = json.loads(body)
    assert result["total"] > 0
    labels = [i["label"] for g in result["groups"] for i in g["items"]]
    assert any("货币" in label for label in labels)


def test_diff_requires_token(http_server):
    base, _ = http_server
    status, _ = _post(base + "/api/diff", b'{"sid": "x"}')
    assert status == 403


def test_records_csv_export(http_server, demo_bytes):
    base, token = http_server
    opened = json.loads(_post(base + "/api/open", demo_bytes, token=token)[1])
    status, body = _post(base + "/api/records/export",
                         json.dumps({"sid": opened["sid"], "save": opened["save"]}).encode(),
                         token=token)
    assert status == 200
    text = body.decode("utf-8")
    assert text.startswith("\ufeff")
    assert "song_id,song_name" in text
    assert len(text.splitlines()) == len(opened["save"]["gameRecord"]["records"]) + 1


def test_records_csv_import(http_server, demo_bytes):
    base, token = http_server
    opened = json.loads(_post(base + "/api/open", demo_bytes, token=token)[1])
    sid = opened["sid"]
    first = opened["save"]["gameRecord"]["records"][0]["name"]

    payload = {"sid": sid, "save": opened["save"],
               "csv": f"song_id,IN_score,IN_acc\r\n{first},654321,88.5\r\n"}
    status, body = _post(base + "/api/records/import",
                         json.dumps(payload).encode(), token=token)
    assert status == 200
    result = json.loads(body)
    assert result["updated"] == 1
    assert result["errors"] == []

    rec = next(r for r in result["save"]["gameRecord"]["records"] if r["name"] == first)
    assert rec["levels"]["IN"]["score"] == 654321


def test_records_csv_requires_token(http_server):
    base, _ = http_server
    assert _post(base + "/api/records/export", b"{}")[0] == 403
    assert _post(base + "/api/records/import", b"{}")[0] == 403


def test_bad_save_returns_422(http_server):
    base, token = http_server
    status, _ = _post(base + "/api/open", b"garbage", token=token)
    assert status == 422


def test_unknown_api_returns_404(http_server):
    base, token = http_server
    status, _ = _post(base + "/api/nope", b"{}", token=token)
    assert status == 404
