"""TapTap 设备码登录：解析、轮询状态机、换 sessionToken、服务端接口与 CLI。

全部离线：HTTP 层用 monkeypatch 替换，不发任何真实请求。
"""

from __future__ import annotations

import io
import json
import time
import urllib.error
import urllib.request

import pytest

from phisave import cli, server, taptap


@pytest.fixture(autouse=True)
def _clean_tap_flows():
    with server._tap_lock:
        server._tap_flows.clear()
    yield
    with server._tap_lock:
        server._tap_flows.clear()


def _post(url: str, payload: dict, token: str | None = None):
    hdrs = {"Content-Type": "application/json"}
    if token:
        hdrs["X-PhiSave-Token"] = token
    req = urllib.request.Request(url, data=json.dumps(payload).encode(), headers=hdrs, method="POST")
    try:
        with urllib.request.urlopen(req, timeout=10) as resp:
            return resp.status, json.loads(resp.read())
    except urllib.error.HTTPError as exc:
        return exc.code, json.loads(exc.read())


# ---------------------------------------------------------------------------
# 设备码 / 轮询状态机
# ---------------------------------------------------------------------------

def test_request_device_code_parses_and_builds_qr(monkeypatch):
    def fake(method, url, **kw):
        assert method == "POST"
        assert url.endswith("/oauth2/v1/device/code")
        form = kw["form"]
        assert form["client_id"] == taptap.PROFILES[False]["client_id"]
        assert json.loads(form["info"])["device_id"]
        return 200, {
            "success": True,
            "data": {
                "device_code": "dev-code",
                "user_code": "ABCD-1234",
                "verification_url": "https://accounts.tapapis.cn/device",
                "interval": "5",
                "expires_in": 120,
            },
        }

    monkeypatch.setattr(taptap, "_http_json", fake)
    info = taptap.request_device_code(False, device_id="dev123")
    assert info["device_code"] == "dev-code"
    assert info["user_code"] == "ABCD-1234"
    assert info["verify_url"] == "https://accounts.tapapis.cn/device"
    # 没给 qrcode_url 时退回带 user_code 的扫码链接
    assert info["qr_url"] == "https://accounts.tapapis.cn/device?qrcode=1&user_code=ABCD-1234"
    assert info["interval"] == 5
    assert info["expires_in"] == 120
    assert info["device_id"] == "dev123"
    assert info["intl"] is False


def test_request_device_code_uses_qrcode_url_and_min_interval(monkeypatch):
    monkeypatch.setattr(taptap, "_http_json", lambda *a, **kw: (200, {
        "device_code": "d",
        "user_code": "U",
        "qrcode_url": "https://example.test/qr.png",
        "interval": 1,
    }))
    info = taptap.request_device_code(True)
    assert info["qr_url"] == "https://example.test/qr.png"
    assert info["interval"] == 2  # 最小 2 秒
    assert info["intl"] is True
    assert info["verify_url"].endswith("/device")


def test_request_device_code_error_raises(monkeypatch):
    monkeypatch.setattr(taptap, "_http_json", lambda *a, **kw: (400, {"error_description": "invalid client"}))
    with pytest.raises(taptap.TapTapError) as exc:
        taptap.request_device_code(False)
    assert "申请授权码失败" in str(exc.value)
    assert "invalid client" in str(exc.value)


def test_poll_token_ok_from_nested_data(monkeypatch):
    monkeypatch.setattr(taptap, "_http_json", lambda *a, **kw: (200, {
        "success": True,
        "data": {"kid": "k1", "mac_key": "m1", "mac_algorithm": "hmac-sha-1", "scope": "public_profile"},
    }))
    res = taptap.poll_token(False, "dev", "code")
    assert res["state"] == "ok"
    assert res["token"]["kid"] == "k1"
    assert res["token"]["mac_key"] == "m1"
    assert "data" not in res["token"]


def test_poll_token_ok_from_top_level_kid(monkeypatch):
    monkeypatch.setattr(taptap, "_http_json", lambda *a, **kw: (200, {"kid": "k2", "mac_key": "m2"}))
    res = taptap.poll_token(False, "dev", "code")
    assert res["state"] == "ok"
    assert res["token"]["kid"] == "k2"


@pytest.mark.parametrize("code,expected", [
    ("authorization_pending", "pending"),
    ("authorization_waiting", "waiting"),
    ("slow_down", "slow_down"),
])
def test_poll_token_waiting_states(monkeypatch, code, expected):
    monkeypatch.setattr(taptap, "_http_json", lambda *a, **kw: (400, {"error": code}))
    res = taptap.poll_token(False, "dev", "code")
    assert res["state"] == expected
    assert res["token"] is None


@pytest.mark.parametrize("code,expected", [
    ("expired_token", "expired"),
    ("invalid_grant", "expired"),
    ("access_denied", "denied"),
    ("server_error", "error"),
])
def test_poll_token_terminal_states(monkeypatch, code, expected):
    monkeypatch.setattr(taptap, "_http_json", lambda *a, **kw: (400, {"error": code}))
    res = taptap.poll_token(False, "dev", "code")
    assert res["state"] == expected
    assert res["message"]


def test_poll_token_server_error_is_retryable(monkeypatch):
    monkeypatch.setattr(taptap, "_http_json", lambda *a, **kw: (503, {"_raw": "busy"}))
    res = taptap.poll_token(False, "dev", "code")
    assert res["state"] == "pending"
    assert "503" in res["message"]


def test_poll_token_network_error_is_retryable(monkeypatch):
    def boom(*a, **kw):
        raise taptap.TapTapError("网络错误：timed out")

    monkeypatch.setattr(taptap, "_http_json", boom)
    res = taptap.poll_token(False, "dev", "code")
    assert res["state"] == "pending"
    assert "timed out" in res["message"]


# ---------------------------------------------------------------------------
# 换 sessionToken
# ---------------------------------------------------------------------------

def test_mac_authorization_format():
    header = taptap.mac_authorization(
        "kid1", "secret", "hmac-sha-1", "GET",
        "https://open.tapapis.cn/account/profile/v1?client_id=abc",
    )
    assert header.startswith('id="kid1",ts="')
    assert 'nonce="' in header
    assert 'mac="' in header


def test_complete_login_exchanges_session(monkeypatch):
    calls = []

    def fake(method, url, form=None, headers=None, raw=None, timeout=20):
        calls.append((method, url, headers, raw))
        if "/account/" in url:
            assert headers["Authorization"].startswith("MAC id=\"k1\"")
            assert "/account/profile/v1?client_id=" in url
            return 200, {"data": {"name": "Neo", "avatar": "a"}}
        assert url.endswith("/1.1/users")
        assert headers["X-LC-Id"] == taptap.PROFILES[False]["client_id"]
        assert "X-LC-Sign" in headers
        payload = json.loads(raw.decode("utf-8"))
        auth = payload["authData"]["taptap"]
        assert auth["kid"] == "k1"
        assert auth["name"] == "Neo"
        return 200, {"sessionToken": "r:abc", "nickname": "Neo"}

    monkeypatch.setattr(taptap, "_http_json", fake)
    result = taptap.complete_login(False, {"kid": "k1", "mac_key": "m1", "scope": "public_profile"})
    assert result["token"] == "r:abc"
    assert result["nickname"] == "Neo"
    assert len(calls) == 2


def test_get_profile_requires_kid_and_mac_key():
    with pytest.raises(taptap.TapTapError) as exc:
        taptap.get_profile(False, {"scope": "public_profile"})
    assert "kid" in str(exc.value)


def test_exchange_session_error_message(monkeypatch):
    monkeypatch.setattr(taptap, "_http_json", lambda *a, **kw: (400, {"error": "invalid authData"}))
    with pytest.raises(taptap.TapTapError) as exc:
        taptap.exchange_session(False, {"name": "Neo"}, {"kid": "k", "mac_key": "m"})
    assert "换取 sessionToken 失败" in str(exc.value)


# ---------------------------------------------------------------------------
# 阻塞式 login()
# ---------------------------------------------------------------------------

def test_login_blocking_flow(monkeypatch):
    monkeypatch.setattr(taptap, "request_device_code", lambda intl=False: {
        "intl": intl, "device_id": "d", "device_code": "c", "user_code": "CODE",
        "verify_url": "https://v", "qr_url": "https://q", "interval": 2, "expires_in": 60,
    })
    states = iter([
        {"state": "pending", "message": "", "token": None},
        {"state": "waiting", "message": "", "token": None},
        {"state": "ok", "message": "", "token": {"kid": "k", "mac_key": "m"}},
    ])
    monkeypatch.setattr(taptap, "poll_token", lambda *a, **kw: next(states))
    monkeypatch.setattr(taptap, "complete_login", lambda intl, tok: {
        "token": "r:done", "nickname": "Neo", "intl": intl, "profile": {}, "user": {},
    })

    opened = []
    seen = []
    ticks = []
    sleeps = []
    result = taptap.login(
        intl=False,
        opener=opened.append,
        on_code=seen.append,
        on_tick=lambda *a: ticks.append(a),
        sleep=sleeps.append,
    )
    assert result["token"] == "r:done"
    assert opened == ["https://q"]
    assert seen and seen[0]["user_code"] == "CODE"
    assert len(ticks) == 2  # pending / waiting 各一次；ok 直接返回不回调
    assert sleeps == [2, 2]


def test_login_slow_down_increases_interval(monkeypatch):
    monkeypatch.setattr(taptap, "request_device_code", lambda intl=False: {
        "intl": intl, "device_id": "d", "device_code": "c", "user_code": "CODE",
        "verify_url": "https://v", "qr_url": "https://q", "interval": 2, "expires_in": 60,
    })
    states = iter([
        {"state": "slow_down", "message": "", "token": None},
        {"state": "ok", "message": "", "token": {"kid": "k", "mac_key": "m"}},
    ])
    monkeypatch.setattr(taptap, "poll_token", lambda *a, **kw: next(states))
    monkeypatch.setattr(taptap, "complete_login", lambda intl, tok: {
        "token": "r:done", "nickname": "Neo", "intl": intl, "profile": {}, "user": {},
    })
    sleeps = []
    taptap.login(open_browser=False, sleep=sleeps.append)
    assert sleeps == [4]


def test_login_terminal_state_raises(monkeypatch):
    monkeypatch.setattr(taptap, "request_device_code", lambda intl=False: {
        "intl": intl, "device_id": "d", "device_code": "c", "user_code": "CODE",
        "verify_url": "https://v", "qr_url": "https://q", "interval": 2, "expires_in": 60,
    })
    monkeypatch.setattr(taptap, "poll_token", lambda *a, **kw: {
        "state": "denied", "message": "你取消了授权", "token": None,
    })
    with pytest.raises(taptap.TapTapError) as exc:
        taptap.login(open_browser=False, sleep=lambda s: None)
    assert "取消" in str(exc.value)


def test_login_timeout_raises(monkeypatch):
    monkeypatch.setattr(taptap, "request_device_code", lambda intl=False: {
        "intl": intl, "device_id": "d", "device_code": "c", "user_code": "CODE",
        "verify_url": "https://v", "qr_url": "https://q", "interval": 2, "expires_in": 60,
    })
    with pytest.raises(taptap.TapTapError) as exc:
        taptap.login(open_browser=False, timeout=-1)
    assert "超时" in str(exc.value)


# ---------------------------------------------------------------------------
# 本地服务接口
# ---------------------------------------------------------------------------

def _fake_device(monkeypatch):
    monkeypatch.setattr(taptap, "request_device_code", lambda intl=False: {
        "intl": intl, "device_id": "dev", "device_code": "dc", "user_code": "WXYZ",
        "verify_url": "https://accounts.tapapis.cn/device",
        "qr_url": "https://accounts.tapapis.cn/device?qrcode=1&user_code=WXYZ",
        "interval": 2, "expires_in": 300,
    })


def test_server_taptap_start_and_poll(http_server, monkeypatch):
    base, token = http_server
    _fake_device(monkeypatch)
    calls = {"poll": 0}

    def fake_poll(intl, device_id, device_code):
        calls["poll"] += 1
        if calls["poll"] == 1:
            return {"state": "pending", "message": "", "token": None}
        return {"state": "ok", "message": "", "token": {"kid": "k", "mac_key": "m"}}

    monkeypatch.setattr(taptap, "poll_token", fake_poll)
    monkeypatch.setattr(taptap, "complete_login", lambda intl, tok: {
        "token": "r:tok", "nickname": "Neo", "intl": intl, "profile": {}, "user": {},
    })

    status, started = _post(base + "/api/taptap/start", {"intl": False, "open": False}, token=token)
    assert status == 200
    assert started["user_code"] == "WXYZ"
    assert started["qr_url"].endswith("user_code=WXYZ")
    flow = started["flow"]

    status, pending = _post(base + "/api/taptap/poll", {"flow": flow}, token=token)
    assert status == 200
    assert pending["status"] == "pending"
    assert pending["interval"] == 2

    status, done = _post(base + "/api/taptap/poll", {"flow": flow}, token=token)
    assert status == 200
    assert done["status"] == "ok"
    assert done["token"] == "r:tok"
    assert done["nickname"] == "Neo"

    # 成功后再轮询直接用缓存结果，不再请求 TapTap
    status, again = _post(base + "/api/taptap/poll", {"flow": flow}, token=token)
    assert status == 200 and again["token"] == "r:tok"
    assert calls["poll"] == 2


def test_server_taptap_start_opens_browser(http_server, monkeypatch):
    base, token = http_server
    _fake_device(monkeypatch)
    opened = []
    monkeypatch.setattr(server, "_open", opened.append)

    status, started = _post(base + "/api/taptap/start", {"intl": True, "open": True}, token=token)
    assert status == 200
    assert started["intl"] is True
    assert opened == [started["qr_url"]]


def test_server_taptap_poll_waiting_and_slow_down(http_server, monkeypatch):
    base, token = http_server
    _fake_device(monkeypatch)
    states = iter([
        {"state": "waiting", "message": "", "token": None},
        {"state": "slow_down", "message": "", "token": None},
    ])
    monkeypatch.setattr(taptap, "poll_token", lambda *a, **kw: next(states))

    _, started = _post(base + "/api/taptap/start", {"open": False}, token=token)
    flow = started["flow"]

    _, waiting = _post(base + "/api/taptap/poll", {"flow": flow}, token=token)
    assert waiting["status"] == "waiting"
    _, slowed = _post(base + "/api/taptap/poll", {"flow": flow}, token=token)
    assert slowed["status"] == "pending"
    assert slowed["interval"] == 4


def test_server_taptap_poll_expired_and_terminal(http_server, monkeypatch):
    base, token = http_server
    _fake_device(monkeypatch)
    _, started = _post(base + "/api/taptap/start", {"open": False}, token=token)
    flow = started["flow"]
    with server._tap_lock:
        server._tap_flows[flow]["expires_at"] = time.time() - 1
    status, expired = _post(base + "/api/taptap/poll", {"flow": flow}, token=token)
    assert status == 200 and expired["status"] == "expired"

    monkeypatch.setattr(taptap, "poll_token", lambda *a, **kw: {
        "state": "denied", "message": "你取消了授权", "token": None,
    })
    _, started2 = _post(base + "/api/taptap/start", {"open": False}, token=token)
    status, denied = _post(base + "/api/taptap/poll", {"flow": started2["flow"]}, token=token)
    assert status == 200 and denied["status"] == "denied"
    assert "取消" in denied["message"]


def test_server_taptap_poll_exchange_error_is_reported(http_server, monkeypatch):
    base, token = http_server
    _fake_device(monkeypatch)
    monkeypatch.setattr(taptap, "poll_token", lambda *a, **kw: {
        "state": "ok", "message": "", "token": {"kid": "k", "mac_key": "m"},
    })

    def bad_complete(intl, tok):
        raise taptap.TapTapError("换取 sessionToken 失败（HTTP 400）")

    monkeypatch.setattr(taptap, "complete_login", bad_complete)
    _, started = _post(base + "/api/taptap/start", {"open": False}, token=token)
    status, res = _post(base + "/api/taptap/poll", {"flow": started["flow"]}, token=token)
    assert status == 200
    assert res["status"] == "error"
    assert "换取 sessionToken 失败" in res["message"]


def test_server_taptap_unknown_flow(http_server):
    base, token = http_server
    status, res = _post(base + "/api/taptap/poll", {"flow": "nope"}, token=token)
    assert status == 400
    assert "失效" in res["error"]


def test_server_taptap_requires_local_token(http_server):
    base, _ = http_server
    assert _post(base + "/api/taptap/start", {"open": False})[0] == 403
    assert _post(base + "/api/taptap/poll", {"flow": "x"})[0] == 403


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def test_login_cli_help():
    buf = io.StringIO()
    import contextlib

    with contextlib.redirect_stdout(buf):
        with pytest.raises(SystemExit):
            cli.main(["login", "--help"])
    text = buf.getvalue()
    assert "--intl" in text
    assert "--no-browser" in text


def test_cli_login_writes_token(tmp_path, monkeypatch):
    import contextlib

    monkeypatch.setattr(taptap, "login", lambda **kw: {
        "token": "r:cli", "nickname": "Neo", "intl": False, "profile": {}, "user": {},
    })
    out = tmp_path / "tok.txt"
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        cli.main(["login", "-o", str(out)])
    assert out.read_text(encoding="utf-8") == "r:cli\n"
    assert "r:cli" in buf.getvalue()
    assert "Neo" in buf.getvalue()


def test_cli_fetch_requires_token_or_login():
    with pytest.raises(SystemExit) as exc:
        cli.main(["fetch"])
    assert "--login" in str(exc.value)


def test_cli_fetch_with_login_uses_logged_in_token(tmp_path, monkeypatch):
    import contextlib

    monkeypatch.setattr(cli, "_taptap_login", lambda args: "r:logged")
    seen = {}

    def fake_fetch(token, intl=False):
        seen["token"] = token
        seen["intl"] = intl
        return {
            "data": b"SAVE",
            "summaryRaw": "",
            "profile": {"nickname": "Neo", "updatedAt": "now", "summary": {"gameVersion": 12, "rks": 15.0}},
        }

    monkeypatch.setattr(cli.cloud, "fetch", fake_fetch)
    out = tmp_path / "game_record.dat"
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        cli.main(["fetch", "--login", "-o", str(out)])
    assert seen == {"token": "r:logged", "intl": False}
    assert out.read_bytes() == b"SAVE"


def test_cli_resolve_token_prefers_explicit():
    class A:
        token = "r:explicit"
        login = False

    assert cli._resolve_token(A()) == "r:explicit"
