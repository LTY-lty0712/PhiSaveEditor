"""Python 版独立窗口（Edge / Chrome 的 --app 模式）与 serve() 的启动逻辑。"""

from __future__ import annotations

import pytest

from phisave import server


# -- 找浏览器 ---------------------------------------------------------------

def test_find_app_browser_env_override(tmp_path, monkeypatch):
    fake = tmp_path / "mybrowser.exe"
    fake.write_bytes(b"")
    monkeypatch.setenv("PHISAVE_BROWSER", str(fake))
    assert server._find_app_browser() == str(fake)


def test_find_app_browser_env_missing(tmp_path, monkeypatch):
    monkeypatch.setenv("PHISAVE_BROWSER", str(tmp_path / "nope.exe"))
    assert server._find_app_browser() is None


def test_find_app_browser_common_path(tmp_path, monkeypatch):
    """候选路径里第一个存在的文件会被选中。"""
    a = tmp_path / "msedge.exe"
    b = tmp_path / "chrome.exe"
    a.write_bytes(b"")
    b.write_bytes(b"")
    monkeypatch.delenv("PHISAVE_BROWSER", raising=False)
    monkeypatch.setattr(
        server,
        "_BROWSERS",
        (("msedge.exe", (str(tmp_path / "missing.exe"), str(a))),
         ("chrome.exe", (str(b),))),
    )
    assert server._find_app_browser() == str(a)


def test_find_app_browser_none(monkeypatch):
    monkeypatch.delenv("PHISAVE_BROWSER", raising=False)
    monkeypatch.setattr(server, "_BROWSERS", ())
    # 清掉注册表查找：伪装成非 Windows
    monkeypatch.setattr(server, "_IS_WIN", False)
    assert server._find_app_browser() is None


# -- 启动参数 ---------------------------------------------------------------

def test_app_window_args():
    args = server._app_window_args(r"C:\\x\\msedge.exe", "http://127.0.0.1:5000/", r"C:\\p")
    assert args[0] == r"C:\\x\\msedge.exe"
    assert "--app=http://127.0.0.1:5000/" in args
    assert r"--user-data-dir=C:\\p" in args
    assert "--window-size=1280,880" in args
    assert "--no-first-run" in args


def test_open_app_window_no_browser(monkeypatch):
    monkeypatch.setattr(server, "_find_app_browser", lambda: None)
    assert server._open_app_window("http://127.0.0.1:1/", 1) is None


class _FakePopen:
    launched: list = []

    def __init__(self, args, **kwargs):
        _FakePopen.launched.append((args, kwargs))


def test_open_app_window_waits_for_window(tmp_path, monkeypatch):
    """启动后等新窗口出现，返回新窗口句柄集合。"""
    exe = tmp_path / "msedge.exe"
    exe.write_bytes(b"")
    monkeypatch.setattr(server, "_find_app_browser", lambda: str(exe))
    monkeypatch.setattr(server, "_app_profile_dir", lambda port: str(tmp_path / f"p{port}"))
    monkeypatch.setattr(server.subprocess, "Popen", _FakePopen)
    monkeypatch.setattr(server, "_IS_WIN", True)
    _FakePopen.launched.clear()
    # 第一次（启动前）只有一个旧窗口；之后多出 101
    seq = iter([{1}, {1}, {1, 101}])
    monkeypatch.setattr(server, "_chrome_windows", lambda: next(seq))
    monkeypatch.setattr(server.time, "sleep", lambda s: None)

    wins = server._open_app_window("http://127.0.0.1:5000/", 5000)
    assert wins == {101}
    args = _FakePopen.launched[-1][0]
    assert "--app=http://127.0.0.1:5000/" in args
    assert any(a.startswith("--user-data-dir=") for a in args)


def test_open_app_window_timeout_returns_none(tmp_path, monkeypatch):
    exe = tmp_path / "msedge.exe"
    exe.write_bytes(b"")
    monkeypatch.setattr(server, "_find_app_browser", lambda: str(exe))
    monkeypatch.setattr(server, "_app_profile_dir", lambda port: str(tmp_path / f"p{port}"))
    monkeypatch.setattr(server.subprocess, "Popen", _FakePopen)
    monkeypatch.setattr(server, "_IS_WIN", True)
    monkeypatch.setattr(server, "_chrome_windows", lambda: {1})
    # monotonic 每次 +100，第一次就超时
    ticks = iter(range(0, 100000, 100))
    monkeypatch.setattr(server.time, "monotonic", lambda: next(ticks))
    assert server._open_app_window("http://127.0.0.1:5000/", 5000) is None


def test_open_app_window_popen_fails(tmp_path, monkeypatch):
    exe = tmp_path / "msedge.exe"
    exe.write_bytes(b"")
    monkeypatch.setattr(server, "_find_app_browser", lambda: str(exe))
    monkeypatch.setattr(server, "_app_profile_dir", lambda port: str(tmp_path / f"p{port}"))

    def boom(*a, **k):
        raise OSError("no")

    monkeypatch.setattr(server.subprocess, "Popen", boom)
    assert server._open_app_window("http://127.0.0.1:5000/", 5000) is None


# -- 关窗退出 / 失败回退 -----------------------------------------------------

class _Httpd:
    def __init__(self):
        self.shutdown_called = False

    def shutdown(self):
        self.shutdown_called = True


def test_wait_windows_close_shuts_down(monkeypatch):
    httpd = _Httpd()
    seq = iter([{7, 8}, {7}, set()])
    monkeypatch.setattr(server, "_chrome_windows", lambda: next(seq))
    monkeypatch.setattr(server.time, "sleep", lambda s: None)
    server._wait_windows_close({7}, httpd)
    assert httpd.shutdown_called is True


def test_wait_windows_close_ignores_other_windows(monkeypatch):
    """用户其他浏览器窗口不相关：只看启动时新出现的那些。"""
    httpd = _Httpd()
    seq = iter([{99}, {99}, set()])
    monkeypatch.setattr(server, "_chrome_windows", lambda: next(seq))
    monkeypatch.setattr(server.time, "sleep", lambda s: None)
    server._wait_windows_close({7}, httpd)
    assert httpd.shutdown_called is True


def test_serve_app_window_exits_with_window(monkeypatch, capsys):
    """独立窗口关掉 → serve_forever 结束 → serve 返回。"""
    removed = []

    class FakeServer:
        server_address = ("127.0.0.1", 54321)

        def __init__(self):
            self.served = False
            self.closed = False
            self.shutdown_called = False

        def serve_forever(self):
            self.served = True

        def shutdown(self):
            self.shutdown_called = True

        def server_close(self):
            self.closed = True

    srv = FakeServer()
    monkeypatch.setattr(server, "ThreadingHTTPServer", lambda addr, h: srv)
    monkeypatch.setattr(server, "_open_app_window", lambda url, port: {7})
    monkeypatch.setattr(server, "_open", lambda u: None)
    monkeypatch.setattr(server, "_wait_windows_close", lambda wins, h: h.shutdown())
    monkeypatch.setattr(server, "_remove_profile", lambda port: removed.append(port))

    class _SyncThread:
        """线程改成同步执行，断言才不用等。"""

        def __init__(self, target=None, args=(), daemon=None):
            self._fn = target
            self._args = args

        def start(self):
            self._fn(*self._args)

    monkeypatch.setattr(server.threading, "Thread", _SyncThread)

    server.serve(port=0, app_window=True)
    assert srv.served is True
    assert srv.closed is True
    assert srv.shutdown_called is True
    assert removed == [54321]
    out = capsys.readouterr().out
    assert "127.0.0.1:54321" in out


def test_serve_app_window_fallback_opens_browser(monkeypatch):
    srv = _Httpd()
    srv.server_address = ("127.0.0.1", 5001)
    srv.serve_forever = lambda: None
    srv.server_close = lambda: None
    opened = []
    monkeypatch.setattr(server, "ThreadingHTTPServer", lambda addr, h: srv)
    monkeypatch.setattr(server, "_open_app_window", lambda url, port: None)
    monkeypatch.setattr(server, "_open", lambda u: opened.append(u))

    class _Timer:
        def __init__(self, delay, fn):
            self.fn = fn

        def start(self):
            self.fn()

    monkeypatch.setattr(server.threading, "Timer", _Timer)
    server.serve(port=0, app_window=True)
    assert opened == ["http://127.0.0.1:5001/"]


# -- CLI 开关 ---------------------------------------------------------------

def test_cli_gui_defaults_to_app_window(monkeypatch):
    calls = []
    monkeypatch.setattr(
        server,
        "serve",
        lambda port, open_browser=True, app_window=True: calls.append(
            (port, open_browser, app_window)
        ),
    )

    from phisave import cli

    cli.main(["gui"])
    cli.main(["gui", "--browser"])
    cli.main(["gui", "--no-browser"])
    assert calls == [
        (0, True, True),
        (0, True, False),
        (0, False, True),
    ]
