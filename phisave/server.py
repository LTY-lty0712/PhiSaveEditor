"""本地 Web 服务：把存档编辑器跑在 127.0.0.1 上。"""

from __future__ import annotations

import json
import mimetypes
import os
import secrets
import subprocess
import threading
import time
import traceback
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from . import cloud, csvio, diff, meta, metaupdate
from ._version import __version__
from .model import SaveFile, SaveFormatError

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.join(HERE, "web")

TOKEN = secrets.token_urlsafe(18)
_sessions: dict[str, dict] = {}
_lock = threading.Lock()


def _new_session(payload: dict) -> str:
    sid = secrets.token_hex(8)
    with _lock:
        _sessions[sid] = payload
    return sid


def _get_session(sid: str) -> dict:
    with _lock:
        if sid not in _sessions:
            raise ValueError("会话已失效，请重新打开存档")
        return _sessions[sid]


class Handler(BaseHTTPRequestHandler):
    server_version = "PhiSave/" + __version__

    # -- 基础 -------------------------------------------------------------
    def log_message(self, fmt, *args):  # 安静一点
        if "--verbose" in os.sys.argv:
            super().log_message(fmt, *args)

    def _send(self, code: int, body: bytes, ctype: str, extra: dict | None = None):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        for k, v in (extra or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def _json(self, obj, code: int = 200):
        self._send(code, json.dumps(obj, ensure_ascii=False).encode(), "application/json; charset=utf-8")

    def _error(self, msg: str, code: int = 400):
        self._json({"error": msg}, code)

    def _body(self) -> bytes:
        n = int(self.headers.get("Content-Length") or 0)
        if n > 64 * 1024 * 1024:
            raise ValueError("请求体过大")
        return self.rfile.read(n) if n else b""

    def _json_body(self) -> dict:
        raw = self._body()
        if not raw:
            return {}
        return json.loads(raw.decode("utf-8"))

    def _check_token(self) -> bool:
        return self.headers.get("X-PhiSave-Token") == TOKEN

    # -- 路由 -------------------------------------------------------------
    def do_GET(self):
        path = urllib.parse.urlparse(self.path).path
        try:
            if path == "/api/config":
                return self._json({"token": TOKEN, "version": __version__})
            if path == "/api/songs":
                return self._json({"songs": meta.songs(), "chapters": meta.chapters()})
            if path == "/api/health":
                return self._json({"ok": True})
            if path == "/api/meta/status":
                return self._json(metaupdate.status())
            return self._static(path)
        except Exception:
            traceback.print_exc()
            self._error("服务器内部错误", 500)

    def do_POST(self):
        path = urllib.parse.urlparse(self.path).path
        try:
            if not self._check_token():
                return self._error("非法请求（缺少本地校验令牌）", 403)
            if path == "/api/open":
                return self._api_open()
            if path == "/api/build":
                return self._api_build()
            if path == "/api/revert":
                return self._api_revert()
            if path == "/api/diff":
                return self._api_diff()
            if path == "/api/records/export":
                return self._api_records_export()
            if path == "/api/records/import":
                return self._api_records_import()
            if path == "/api/cloud/fetch":
                return self._api_cloud_fetch()
            if path == "/api/cloud/upload":
                return self._api_cloud_upload()
            if path == "/api/cloud/profile":
                return self._api_cloud_profile()
            if path == "/api/meta/update":
                return self._api_meta_update()
            if path == "/api/meta/reset":
                return self._api_meta_reset()
            return self._error("未知接口", 404)
        except SaveFormatError as exc:
            self._error(str(exc), 422)
        except cloud.CloudError as exc:
            self._error(str(exc), 400)
        except metaupdate.MetaError as exc:
            self._error(str(exc), 400)
        except Exception as exc:
            traceback.print_exc()
            self._error(str(exc) or "未知错误", 500)

    # -- 曲库 -------------------------------------------------------------
    def _api_meta_update(self):
        data = self._json_body()
        url = (data.get("url") or "").strip()
        # url 为空 = 自动获取最新：从社区源列表里逐个尝试
        info = metaupdate.install(url or None)
        self._json({**info, "status": metaupdate.status()})

    def _api_meta_reset(self):
        removed = metaupdate.reset()
        self._json({"removed": removed, "status": metaupdate.status()})

    # -- 静态文件 ---------------------------------------------------------
    def _static(self, path: str):
        if path in ("/", ""):
            path = "/index.html"
        full = os.path.normpath(os.path.join(WEB, path.lstrip("/")))
        if not full.startswith(WEB) or not os.path.isfile(full):
            return self._send(404, b"Not Found", "text/plain")
        ctype = mimetypes.guess_type(full)[0] or "application/octet-stream"
        if ctype.startswith("text/") or ctype in ("application/javascript", "application/json"):
            ctype += "; charset=utf-8"
        with open(full, "rb") as f:
            self._send(200, f.read(), ctype)

    # -- 接口 -------------------------------------------------------------
    def _api_open(self):
        raw = self._body()
        name = urllib.parse.unquote(self.headers.get("X-Filename") or "game_record.dat")
        save = SaveFile.from_bytes(raw, name)
        sid = _new_session({"save": save, "original": raw, "name": name, "cloud": None})
        self._json({
            "sid": sid,
            "filename": name,
            "size": len(raw),
            "save": save.to_json()["entries"],
            "warnings": save.format_warnings(),
        })

    def _api_build(self):
        data = self._json_body()
        sess = _get_session(data["sid"])
        # 复用会话里的 SaveFile，而不是新建一个：这样 extra_files（游戏以后
        # 可能新增的 ZIP 条目）和 raw_entries（解析失败的条目）都会被带回去，
        # 保证「无损往返」在 Web 这条路径上同样成立。
        save = sess["save"]
        save.entries = data["save"]
        blob = save.to_bytes()
        name = sess.get("name") or "game_record.dat"
        if name.endswith(".dat"):
            out = name
        else:
            out = "game_record.dat"
        self._send(200, blob, "application/octet-stream",
                   {"Content-Disposition": f"attachment; filename*=UTF-8''{urllib.parse.quote(out)}"})

    def _api_revert(self):
        data = self._json_body()
        sess = _get_session(data["sid"])
        name = sess.get("name") or "game_record.dat"
        self._send(200, sess["original"], "application/octet-stream",
                   {"Content-Disposition": f"attachment; filename*=UTF-8''{urllib.parse.quote(name)}"})

    def _api_diff(self):
        """原始存档 vs 前端当前内存里的存档。

        改动只存在于浏览器内存，服务端会话里还是打开时的快照，所以这里必须
        接收前端传来的 entries，否则永远比出「没有改动」。
        """
        data = self._json_body()
        sess = _get_session(data["sid"])
        base = SaveFile.from_bytes(sess["original"], sess.get("name") or "")
        cur = SaveFile()
        cur.entries = data.get("save") or sess["save"].entries
        self._json(diff.diff_saves(base, cur))

    def _api_records_export(self):
        data = self._json_body()
        _get_session(data["sid"])
        cur = SaveFile()
        cur.entries = data.get("save") or {}
        body = csvio.records_to_csv(cur).encode("utf-8")
        self._send(200, body, "text/csv; charset=utf-8", {
            "Content-Disposition": "attachment; filename*=UTF-8''records.csv",
        })

    def _api_records_import(self):
        data = self._json_body()
        _get_session(data["sid"])
        cur = SaveFile()
        cur.entries = data.get("save") or {}
        result = csvio.apply_csv(cur, data.get("csv") or "")
        self._json({"save": cur.entries, **result})

    def _api_cloud_profile(self):
        data = self._json_body()
        token = (data.get("token") or "").strip()
        if not token:
            return self._error("请先填写 sessionToken")
        info = cloud.profile(token, bool(data.get("intl")))
        self._json(info)

    def _api_cloud_fetch(self):
        data = self._json_body()
        token = (data.get("token") or "").strip()
        if not token:
            return self._error("请先填写 sessionToken")
        result = cloud.fetch(token, bool(data.get("intl")))
        save = SaveFile.from_bytes(result["data"], "game_record.dat")
        sid = _new_session({
            "save": save,
            "original": result["data"],
            "name": "game_record.dat",
            "cloud": {"token": token, "intl": bool(data.get("intl")), "saveObjectId": result["saveObjectId"],
                      "fileObjectId": result["fileObjectId"], "userObjectId": result["userObjectId"],
                      "summary": result["summaryRaw"], "profile": result["profile"]},
        })
        self._json({
            "sid": sid,
            "filename": "game_record.dat",
            "size": len(result["data"]),
            "save": save.to_json()["entries"],
            "profile": result["profile"],
            "warnings": save.format_warnings(),
        })

    def _api_cloud_upload(self):
        data = self._json_body()
        sess = _get_session(data["sid"])
        ctx = sess.get("cloud")
        if not ctx:
            return self._error("当前会话不是云端存档，请先从云端获取")
        token = (data.get("token") or ctx["token"]).strip()
        save = SaveFile()
        save.entries = data["save"]
        blob = save.to_bytes()
        info = cloud.upload(token, bool(ctx.get("intl")), blob, save, ctx)
        self._json(info)


def serve(port: int = 0, open_browser: bool = True, app_window: bool = True):
    """起本地服务。

    ``app_window=True`` 时优先用 Edge / Chrome 的 ``--app`` 模式开一个独立窗口
    （没有地址栏和标签页，看起来就是个普通应用；关掉窗口服务也跟着退）；
    找不到浏览器或窗口没起来，再退回系统默认浏览器。
    """
    httpd = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    real_port = httpd.server_address[1]
    url = f"http://127.0.0.1:{real_port}/"
    print("\n  PhiSave 存档工坊")
    print(f"  → {url}\n")
    print("  按 Ctrl+C 退出\n")
    wins: set[int] = set()
    if open_browser:
        if app_window:
            wins = _open_app_window(url, real_port) or set()
        if not wins:
            threading.Timer(0.6, lambda: _open(url)).start()
        else:
            threading.Thread(
                target=_wait_windows_close,
                args=(wins, httpd),
                daemon=True,
            ).start()
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print("\n  已退出")
    finally:
        httpd.server_close()
        if wins:
            _remove_profile(real_port)


def _open(url: str):
    try:
        import webbrowser
        webbrowser.open(url)
    except Exception:
        pass


# -- 独立窗口（Edge / Chrome 的 --app 模式） --------------------------------

# 窗口句柄检测与注册表查找都是 Windows 专有；非 Windows 直接走默认浏览器
_IS_WIN = os.name == "nt"

# 常见安装位置；找不到再翻注册表 App Paths。顺序：Edge 优先（Win10/11 自带）。
_BROWSERS = (
    (
        "msedge.exe",
        (
            r"%ProgramFiles(x86)%\Microsoft\Edge\Application\msedge.exe",
            r"%ProgramFiles%\Microsoft\Edge\Application\msedge.exe",
            r"%LocalAppData%\Microsoft\Edge\Application\msedge.exe",
        ),
    ),
    (
        "chrome.exe",
        (
            r"%ProgramFiles%\Google\Chrome\Application\chrome.exe",
            r"%ProgramFiles(x86)%\Google\Chrome\Application\chrome.exe",
            r"%LocalAppData%\Google\Chrome\Application\chrome.exe",
        ),
    ),
)


def _find_app_browser() -> str | None:
    """找一个能开 ``--app`` 独立窗口的 Chromium 浏览器；找不到返回 None。

    ``PHISAVE_BROWSER`` 可以指定具体可执行文件（测试 / 用户装了别的 Chromium 时用）。
    """
    forced = (os.environ.get("PHISAVE_BROWSER") or "").strip()
    if forced:
        return forced if os.path.isfile(forced) else None
    for _exe, cands in _BROWSERS:
        for c in cands:
            p = os.path.expandvars(c)
            if os.path.isfile(p):
                return p
    if _IS_WIN:
        try:
            import winreg

            for exe, _cands in _BROWSERS:
                for root in (winreg.HKEY_LOCAL_MACHINE, winreg.HKEY_CURRENT_USER):
                    try:
                        key = r"SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths\\" + exe
                        with winreg.OpenKey(root, key) as k:
                            p = (winreg.QueryValue(k, None) or "").strip().strip('"')
                        if p and os.path.isfile(p):
                            return p
                    except OSError:
                        continue
        except Exception:
            pass
    return None


def _app_window_args(exe: str, url: str, profile: str) -> list[str]:
    """独立窗口的启动参数。

    用独立的 ``--user-data-dir``，否则窗口会并进用户正在用的浏览器进程里，
    关窗检测会误判成用户的其他窗口。窗口尺寸按 1280x880 开，够放下整个界面。
    """
    return [
        exe,
        f"--app={url}",
        f"--user-data-dir={profile}",
        "--window-size=1280,880",
        "--no-first-run",
        "--no-default-browser-check",
    ]


def _app_profile_dir(port: int) -> str:
    """这次独立窗口用的浏览器配置目录（放系统临时目录，不污染 ~/.phisave）。"""
    import tempfile

    return os.path.join(tempfile.gettempdir(), f"phisave-app-{port}")


def _chrome_windows() -> set[int]:
    """当前所有可见的 Chromium 顶层窗口句柄（类名 Chrome_WidgetWin_1）。"""
    if not _IS_WIN:
        return set()
    try:
        import ctypes
        from ctypes import wintypes

        user32 = ctypes.windll.user32
        out: set[int] = set()
        proto = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

        def cb(hwnd, _lparam):
            if user32.IsWindowVisible(hwnd):
                buf = ctypes.create_unicode_buffer(64)
                if user32.GetClassNameW(hwnd, buf, 64) and buf.value == "Chrome_WidgetWin_1":
                    out.add(int(hwnd))
            return True

        user32.EnumWindows(proto(cb), 0)
        return out
    except Exception:
        return set()


def _wait_new_windows(before: set[int], timeout: float = 12.0) -> set[int] | None:
    """等独立窗口出现：返回新出现的窗口集合；超时返回 None。"""
    if not _IS_WIN:
        return None
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        new = _chrome_windows() - before
        if new:
            return new
        time.sleep(0.25)
    return None


def _open_app_window(url: str, port: int):
    """用浏览器的 ``--app`` 模式开独立窗口。

    成功返回新窗口的 HWND 集合（后面靠它判断窗口有没有关）；浏览器找不到 /
    窗口没起来返回 None，调用方退回默认浏览器。

    注意不能靠 Popen 的进程等窗口关闭：Edge 的启动器进程把活交给主进程后
    几百毫秒就退了，所以这里改成盯窗口句柄。
    """
    exe = _find_app_browser()
    if not exe:
        return None
    profile = _app_profile_dir(port)
    try:
        os.makedirs(profile, exist_ok=True)
    except OSError:
        return None
    before = _chrome_windows()
    args = _app_window_args(exe, url, profile)
    try:
        kwargs = dict(
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        if _IS_WIN:
            kwargs["creationflags"] = 0x00000008  # DETACHED_PROCESS
        subprocess.Popen(args, **kwargs)
    except OSError:
        return None
    return _wait_new_windows(before)


def _wait_windows_close(wins: set[int], httpd):
    """等独立窗口全部关掉，然后停服务。"""
    try:
        while True:
            time.sleep(0.5)
            if not (_chrome_windows() & wins):
                break
        httpd.shutdown()
    except Exception:
        pass


def _remove_profile(port: int):
    """关窗后清掉这次用的临时浏览器配置目录。

    刚检测到窗口销毁时 Edge 的进程可能还在退出，目录会被占用导致删不干净，
    所以隔一会儿重试几次（总共最多 3 秒）。
    """
    import shutil

    path = _app_profile_dir(port)
    for _ in range(6):
        try:
            shutil.rmtree(path, ignore_errors=True)
        except Exception:
            pass
        if not os.path.exists(path):
            return
        time.sleep(0.5)
