"""Python 版独立窗口（Edge / Chrome 的 --app 模式）与 serve() 的启动逻辑。"""

from __future__ import annotations

import inspect

import pytest

from phisave import server


class _SyncThread:
    """把线程改成同步执行，断言才不用等。"""

    def __init__(self, target=None, args=(), daemon=None):
        self._fn = target
        self._args = args

    def start(self):
        self._fn(*self._args)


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


def _win(title: str, exe: str) -> dict:
    return {"title": title, "exe": exe}


def test_open_app_window_waits_for_window(tmp_path, monkeypatch):
    """启动后等新窗口出现，返回新窗口句柄集合（标题变成 PhiSave 才算）。"""
    exe = tmp_path / "msedge.exe"
    exe.write_bytes(b"")
    monkeypatch.setattr(server, "_find_app_browser", lambda: str(exe))
    monkeypatch.setattr(server, "_app_profile_dir", lambda port: str(tmp_path / f"p{port}"))
    monkeypatch.setattr(server.subprocess, "Popen", _FakePopen)
    monkeypatch.setattr(server, "_IS_WIN", True)
    _FakePopen.launched.clear()
    # 启动前只有旧窗口；之后新窗口先显示 URL 标题，加载完才变成页面标题
    seq = iter([
        {1: _win("old", str(exe))},
        {1: _win("old", str(exe)), 101: _win("127.0.0.1_/", str(exe))},
        {1: _win("old", str(exe)), 101: _win("PhiSave · Phigros 存档工坊", str(exe))},
    ])
    monkeypatch.setattr(server, "_enum_chromium_windows", lambda: next(seq))
    monkeypatch.setattr(server.time, "sleep", lambda s: None)

    wins = server._open_app_window("http://127.0.0.1:5000/", 5000)
    assert wins == {101}
    args = _FakePopen.launched[-1][0]
    assert "--app=http://127.0.0.1:5000/" in args
    assert any(a.startswith("--user-data-dir=") for a in args)


def test_open_app_window_ignores_other_electron_windows(tmp_path, monkeypatch):
    """QQ / 微信 / VS Code 这类 Electron 窗口不能当成自己的窗口。"""
    exe = tmp_path / "msedge.exe"
    exe.write_bytes(b"")
    monkeypatch.setattr(server, "_find_app_browser", lambda: str(exe))
    monkeypatch.setattr(server, "_app_profile_dir", lambda port: str(tmp_path / f"p{port}"))
    monkeypatch.setattr(server.subprocess, "Popen", _FakePopen)
    monkeypatch.setattr(server, "_IS_WIN", True)
    monkeypatch.setattr(server.time, "sleep", lambda s: None)
    qq = r"C://Program Files//Tencent//QQ//QQ.exe"
    seq = iter([
        {},
        {200: _win("QQ", qq)},
        {200: _win("QQ", qq), 201: _win("PhiSave · Phigros 存档工坊", str(exe))},
    ])
    monkeypatch.setattr(server, "_enum_chromium_windows", lambda: next(seq))

    wins = server._open_app_window("http://127.0.0.1:5000/", 5000)
    assert wins == {201}


def test_wait_new_windows_falls_back_to_exe_match(tmp_path, monkeypatch):
    """页面标题一直没变（比如加载失败）时，超时后仍按进程 exe 认窗口。"""
    exe = tmp_path / "chrome.exe"
    exe.write_bytes(b"")
    monkeypatch.setattr(server, "_IS_WIN", True)
    monkeypatch.setattr(
        server,
        "_enum_chromium_windows",
        lambda: {300: _win("127.0.0.1_/", str(exe)), 301: _win("QQ", r"C://QQ//QQ.exe")},
    )
    # 第一次 deadline=0+30；进循环一次（没等到标题）后再看时间已过 30 秒
    ticks = iter([0.0, 0.0, 1000.0])
    monkeypatch.setattr(server.time, "monotonic", lambda: next(ticks))
    monkeypatch.setattr(server.time, "sleep", lambda s: None)

    assert server._wait_new_windows(set(), str(exe)) == {300}


def test_open_app_window_timeout_returns_none(tmp_path, monkeypatch):
    exe = tmp_path / "msedge.exe"
    exe.write_bytes(b"")
    monkeypatch.setattr(server, "_find_app_browser", lambda: str(exe))
    monkeypatch.setattr(server, "_app_profile_dir", lambda port: str(tmp_path / f"p{port}"))
    monkeypatch.setattr(server.subprocess, "Popen", _FakePopen)
    monkeypatch.setattr(server, "_IS_WIN", True)
    monkeypatch.setattr(server, "_enum_chromium_windows", lambda: {1: _win("old", str(exe))})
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
    monkeypatch.setattr(server.threading, "Thread", _SyncThread)

    server.serve(port=0, app_window=True)
    assert opened == ["http://127.0.0.1:5001/"]


def test_serve_app_window_launch_in_background_thread(monkeypatch):
    """开窗不能挡住 serve_forever：serve 返回前窗口检测还没结束也要能进服务循环。"""
    srv = _Httpd()
    srv.server_address = ("127.0.0.1", 5002)
    started = []

    def serve_forever():
        started.append(True)

    srv.serve_forever = serve_forever
    srv.server_close = lambda: None
    monkeypatch.setattr(server, "ThreadingHTTPServer", lambda addr, h: srv)
    monkeypatch.setattr(server, "_open_app_window", lambda url, port: {9})
    monkeypatch.setattr(server, "_wait_windows_close", lambda wins, h: None)

    class _NoopThread:
        def __init__(self, target=None, args=(), daemon=None):
            self._target = target

        def start(self):
            pass  # 故意不执行：模拟窗口还在检测中

    monkeypatch.setattr(server.threading, "Thread", _NoopThread)
    server.serve(port=0, app_window=True)
    assert started == [True]


# -- CLI 开关 ---------------------------------------------------------------

def test_cli_gui_defaults_to_app_window(monkeypatch):
    calls = []
    monkeypatch.setattr(
        server,
        "serve",
        lambda port, open_browser=True, app_window=True, mobile=False: calls.append(
            (port, open_browser, app_window, mobile)
        ),
    )

    from phisave import cli

    cli.main(["gui"])
    cli.main(["gui", "--browser"])
    cli.main(["gui", "--no-browser"])
    cli.main(["gui", "--mobile"])
    assert calls == [
        (0, True, True, False),
        (0, True, False, False),
        (0, False, True, False),
        (0, True, True, True),
    ]


# -- 默认浏览器兜底 / 注册表命令解析 / 日志 --------------------------------

def test_exe_from_command(tmp_path):
    exe = tmp_path / "chrome.exe"
    exe.write_bytes(b"")
    quoted = f'"{exe}" --single-argument %1'
    assert server._exe_from_command(quoted) == str(exe)
    plain = f"{exe} --flag"
    assert server._exe_from_command(plain) == str(exe)
    assert server._exe_from_command("") is None
    assert server._exe_from_command('"C:////nope////chrome.exe" %1') is None


def test_find_app_browser_default_browser_fallback(tmp_path, monkeypatch):
    """固定路径和 App Paths 都没有时，看默认浏览器是不是 Chromium 系。"""
    exe = tmp_path / "chrome.exe"
    exe.write_bytes(b"")
    monkeypatch.delenv("PHISAVE_BROWSER", raising=False)
    monkeypatch.setattr(server, "_BROWSERS", ())
    monkeypatch.setattr(server, "_IS_WIN", True)
    # 跳过注册表 App Paths：让 winreg.OpenKey 直接抛 OSError
    monkeypatch.setattr(server, "_default_browser_exe", lambda: str(exe))
    assert server._find_app_browser() == str(exe)

    other = tmp_path / "firefox.exe"
    other.write_bytes(b"")
    monkeypatch.setattr(server, "_default_browser_exe", lambda: str(other))
    # 本机若装了 Edge / Chrome，固定路径会先命中；这里把候选清空后应返回 None
    assert server._find_app_browser() is None


def test_gui_log_writes_and_rotates(tmp_path, monkeypatch):
    monkeypatch.setattr(server.meta, "HOME", str(tmp_path))
    server._gui_log("hello 测试")
    log = tmp_path / "gui.log"
    assert log.is_file()
    text = log.read_text(encoding="utf-8")
    assert "hello 测试" in text
    assert f"[{server.__version__}]" in text

    # 超过 32 KB 自动转成 .old，重新开始写
    log.write_text("x" * (33 * 1024), encoding="utf-8")
    server._gui_log("again")
    assert (tmp_path / "gui.log.old").is_file()
    assert "again" in log.read_text(encoding="utf-8")


def test_wait_new_windows_timeout_default():
    """等窗口的超时给足 30 秒，别让冷启动的浏览器被误判成失败。"""
    default = inspect.signature(server._wait_new_windows).parameters["timeout"].default
    assert default >= 30.0


def test_app_window_args_has_speed_flags():
    args = server._app_window_args("chrome.exe", "http://127.0.0.1:1/", "C:////p")
    for flag in ("--disable-background-networking", "--disable-sync", "--disable-extensions"):
        assert flag in args
