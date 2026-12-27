"""本地 Web 服务：把存档编辑器跑在 127.0.0.1 上。"""

from __future__ import annotations

import json
import mimetypes
import os
import secrets
import subprocess
import sys
import threading
import time
import traceback
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

from . import cloud, csvio, diff, meta, metaupdate, taptap
from ._version import __version__
from .model import SaveFile, SaveFormatError

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.join(HERE, "web")

TOKEN = secrets.token_urlsafe(18)
_sessions: dict[str, dict] = {}
_lock = threading.Lock()

# TapTap 设备码登录：flow_id -> 登录流程状态（只在内存里，不落盘）
_tap_flows: dict[str, dict] = {}
_tap_lock = threading.Lock()
_TAP_FLOW_TTL = 900  # 15 分钟后清掉已结束的流程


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
                return self._json({
                    "token": TOKEN,
                    "version": __version__,
                    # 移动端壳（Android / iOS）里 WebView 没有文件选择与下载能力，
                    # 界面据此隐藏本地文件入口、改为引导使用云存档。
                    "mobile": bool(getattr(self.server, "phisave_mobile", False)),
                })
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
                # 先把请求体读掉再回 403：否则客户端可能还在写 body 时连接就被关掉，
                # Windows 上会抛 ConnectionAbortedError（WinError 10053）。
                try:
                    self._body()
                except Exception:
                    pass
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
            if path == "/api/taptap/start":
                return self._api_taptap_start()
            if path == "/api/taptap/poll":
                return self._api_taptap_poll()
            if path == "/api/meta/update":
                return self._api_meta_update()
            if path == "/api/meta/reset":
                return self._api_meta_reset()
            return self._error("未知接口", 404)
        except SaveFormatError as exc:
            self._error(str(exc), 422)
        except cloud.CloudError as exc:
            self._error(str(exc), 400)
        except taptap.TapTapError as exc:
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

    # -- TapTap 登录（设备码流程） -----------------------------------------
    def _api_taptap_start(self):
        """申请授权码并登记一条登录流程；默认顺便打开浏览器授权页。"""
        data = self._json_body()
        intl = bool(data.get("intl"))
        info = taptap.request_device_code(intl)
        now = time.time()
        flow_id = secrets.token_hex(8)
        with _tap_lock:
            # 清掉过期的旧流程，避免内存里越积越多
            for fid in [k for k, v in _tap_flows.items() if now - v.get("created", 0) > _TAP_FLOW_TTL]:
                _tap_flows.pop(fid, None)
            _tap_flows[flow_id] = {
                "intl": intl,
                "device_id": info["device_id"],
                "device_code": info["device_code"],
                "user_code": info["user_code"],
                "verify_url": info["verify_url"],
                "qr_url": info["qr_url"],
                "interval": info["interval"],
                "expires_at": now + info["expires_in"],
                "created": now,
                "status": "pending",
                "message": "",
                "result": None,
            }
        if data.get("open", True):
            _open(info["qr_url"] or info["verify_url"])
        self._json({
            "flow": flow_id,
            "intl": intl,
            "user_code": info["user_code"],
            "verify_url": info["verify_url"],
            "qr_url": info["qr_url"],
            "interval": info["interval"],
            "expires_in": info["expires_in"],
        })

    def _api_taptap_poll(self):
        """前端定时调用：查询一次授权进度，成功后返回 sessionToken。"""
        data = self._json_body()
        flow_id = (data.get("flow") or "").strip()
        with _tap_lock:
            flow = _tap_flows.get(flow_id)
            snapshot = dict(flow) if flow is not None else None
        if snapshot is None:
            return self._error("登录会话已失效，请重新获取授权码", 400)
        if snapshot["status"] == "ok" and snapshot["result"]:
            return self._json(self._tap_ok_payload(snapshot["result"]))
        if snapshot["status"] in ("expired", "denied", "error"):
            return self._json({"status": snapshot["status"], "message": snapshot["message"]})
        if time.time() > snapshot["expires_at"]:
            with _tap_lock:
                flow["status"] = "expired"
                flow["message"] = "授权码已过期，请重新获取"
            return self._json({"status": "expired", "message": "授权码已过期，请重新获取"})

        res = taptap.poll_token(snapshot["intl"], snapshot["device_id"], snapshot["device_code"])
        state = res["state"]
        if state == "ok":
            try:
                result = taptap.complete_login(snapshot["intl"], res["token"])
            except taptap.TapTapError as exc:
                with _tap_lock:
                    flow["status"] = "error"
                    flow["message"] = str(exc)
                return self._json({"status": "error", "message": str(exc)})
            with _tap_lock:
                flow["status"] = "ok"
                flow["message"] = ""
                flow["result"] = result
            return self._json(self._tap_ok_payload(result))
        if state in ("pending", "waiting", "slow_down"):
            with _tap_lock:
                if state == "slow_down":
                    flow["interval"] = min(int(flow.get("interval") or 2) + 2, 8)
                flow["status"] = "waiting" if state == "waiting" else "pending"
                interval = flow["interval"]
                status = flow["status"]
            return self._json({
                "status": status,
                "interval": interval,
                "message": res.get("message") or "",
            })
        status = state if state in ("expired", "denied") else "error"
        message = res.get("message") or "授权失败"
        with _tap_lock:
            flow["status"] = status
            flow["message"] = message
        self._json({"status": status, "message": message})

    @staticmethod
    def _tap_ok_payload(result: dict) -> dict:
        return {
            "status": "ok",
            "token": result["token"],
            "nickname": result.get("nickname") or "",
            "intl": bool(result.get("intl")),
        }


def create_server(port: int = 0, mobile: bool = False) -> ThreadingHTTPServer:
    """创建本地服务但不启动事件循环。

    桌面端由 :func:`serve` 调用；移动端（Android / iOS）在后台线程里跑
    ``serve_forever()``，WebView 加载 ``http://127.0.0.1:<port>/``。
    ``mobile=True`` 时 ``/api/config`` 会带上 ``mobile: true``，前端据此切换成
    云存档优先的界面。
    """
    httpd = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    httpd.phisave_mobile = bool(mobile)  # type: ignore[attr-defined]
    return httpd


def serve(port: int = 0, open_browser: bool = True, app_window: bool = True, mobile: bool = False):
    """起本地服务。

    ``app_window=True`` 时优先用 Edge / Chrome 的 ``--app`` 模式开一个独立窗口
    （没有地址栏和标签页，看起来就是个普通应用；关掉窗口服务也跟着退）；
    找不到浏览器或窗口没起来，再退回系统默认浏览器。
    """
    httpd = create_server(port, mobile=mobile)
    real_port = httpd.server_address[1]
    url = f"http://127.0.0.1:{real_port}/"
    print("\n  PhiSave 存档工坊")
    print(f"  → {url}\n")
    print("  按 Ctrl+C 退出\n")
    _gui_log(f"serve port={real_port} app_window={app_window} open_browser={open_browser}")
    wins: dict[str, set[int]] = {"hwnds": set()}
    if open_browser:
        if app_window:
            # 开窗口放后台线程：serve_forever 必须马上开始处理请求，否则浏览器
            # 窗口先弹出来、页面却在等响应（白屏转圈，要等窗口检测那几十秒）。
            threading.Thread(
                target=_launch_app_window,
                args=(url, real_port, httpd, wins),
                daemon=True,
            ).start()
        else:
            threading.Timer(0.6, lambda: _open(url)).start()
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print("\n  已退出")
    finally:
        httpd.server_close()
        if wins["hwnds"]:
            _remove_profile(real_port)


def _launch_app_window(url: str, port: int, httpd, holder: dict):
    """后台线程：开独立窗口；成功就盯着它，失败就退回默认浏览器。"""
    wins = _open_app_window(url, port)
    if not wins:
        _gui_log("app window not available, falling back to default browser")
        _open(url)
        return
    holder["hwnds"] = wins
    _wait_windows_close(wins, httpd)


def _open(url: str):
    """用系统默认方式打开链接。

    Linux 上优先走 ``xdg-open``（无桌面环境或没装时再退回 ``webbrowser``）；
    其它平台直接交给 ``webbrowser``。
    """
    try:
        if sys.platform.startswith("linux"):
            import shutil

            opener = shutil.which("xdg-open")
            if opener:
                subprocess.Popen(
                    [opener, url],
                    stdin=subprocess.DEVNULL,
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                )
                return
    except Exception:
        pass
    try:
        import webbrowser

        webbrowser.open(url)
    except Exception:
        pass


# -- 独立窗口（Edge / Chrome 的 --app 模式） --------------------------------

# 窗口句柄检测与注册表查找都是 Windows 专有；非 Windows 直接走默认浏览器
_IS_WIN = os.name == "nt"

# 常见安装位置；找不到再翻注册表 App Paths，最后看默认浏览器是不是 Chromium 系。
# 顺序：Edge 优先（Win10/11 自带）。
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

# 能开 --app 独立窗口的浏览器可执行文件名（默认浏览器不是这几个就不算数）
_CHROMIUM_EXES = ("msedge.exe", "chrome.exe", "chromium.exe", "brave.exe", "vivaldi.exe")


def _gui_log(msg: str):
    """把开窗过程记到 ``~/.phisave/gui.log``，出问题时好排查（保留最近 32 KB）。"""
    try:
        os.makedirs(meta.HOME, exist_ok=True)
        path = os.path.join(meta.HOME, "gui.log")
        if os.path.isfile(path) and os.path.getsize(path) > 32 * 1024:
            os.replace(path, path + ".old")
        with open(path, "a", encoding="utf-8") as f:
            f.write("%s [%s] %s\n" % (time.strftime("%Y-%m-%d %H:%M:%S"), __version__, msg))
    except Exception:
        pass


def _exe_from_command(cmd: str) -> str | None:
    """从注册表里的启动命令抠出 exe 路径。

    形如 ``"C:////Program Files////Google////Chrome////Application////chrome.exe" --single-argument %1``
    或 ``C:////x////chrome.exe --flag``。
    """
    cmd = (cmd or "").strip()
    if not cmd:
        return None
    if cmd.startswith('"'):
        end = cmd.find('"', 1)
        path = cmd[1:end] if end > 0 else cmd.strip('"')
    else:
        path = cmd.split(" ", 1)[0]
    path = os.path.expandvars(path.strip())
    return path if path and os.path.isfile(path) else None


def _default_browser_exe() -> str | None:
    """默认 http 处理程序对应的 exe（Chrome 装在非标准位置时兜底）。"""
    if not _IS_WIN:
        return None
    try:
        import winreg

        with winreg.OpenKey(
            winreg.HKEY_CURRENT_USER,
            r"Software\Microsoft\Windows\Shell\Associations\UrlAssociations\http\UserChoice",
        ) as k:
            prog = (winreg.QueryValueEx(k, "ProgId")[0] or "").strip()
        if not prog:
            return None
        with winreg.OpenKey(winreg.HKEY_CLASSES_ROOT, prog + r"\shell\open\command") as k:
            cmd = winreg.QueryValue(k, None)
        return _exe_from_command(cmd)
    except OSError:
        return None


def _find_app_browser() -> str | None:
    """找一个能开 ``--app`` 独立窗口的 Chromium 浏览器；找不到返回 None。

    ``PHISAVE_BROWSER`` 可以指定具体可执行文件（测试 / 用户装了别的 Chromium 时用）。
    查找顺序：固定安装路径 → 注册表 App Paths → 默认浏览器的 exe。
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
                        key = r"SOFTWARE\Microsoft\Windows\CurrentVersion\App Paths" + "\\" + exe
                        with winreg.OpenKey(root, key) as k:
                            p = (winreg.QueryValue(k, None) or "").strip().strip('"')
                        if p and os.path.isfile(p):
                            return p
                    except OSError:
                        continue
        except Exception:
            pass
        try:
            exe = _default_browser_exe()
            if exe and os.path.basename(exe).lower() in _CHROMIUM_EXES:
                return exe
        except Exception:
            pass
    return None


def _app_window_args(exe: str, url: str, profile: str) -> list[str]:
    """独立窗口的启动参数。

    用独立的 ``--user-data-dir``，否则窗口会并进用户正在用的浏览器进程里，
    关窗检测会误判成用户的其他窗口。窗口尺寸按 1280x880 开，够放下整个界面。
    后面几个开关是关掉后台联网 / 组件更新 / 同步 / 扩展这些新 profile 首次启动
    会做的事——实测能把窗口出来的时间从 8 秒压到 2~3 秒。
    """
    return [
        exe,
        f"--app={url}",
        f"--user-data-dir={profile}",
        "--window-size=1280,880",
        "--no-first-run",
        "--no-default-browser-check",
        "--disable-background-networking",
        "--disable-component-update",
        "--disable-default-apps",
        "--disable-sync",
        "--disable-extensions",
        "--no-service-autorun",
    ]


def _app_profile_dir(port: int) -> str:
    """这次独立窗口用的浏览器配置目录（放系统临时目录，不污染 ~/.phisave）。"""
    import tempfile

    return os.path.join(tempfile.gettempdir(), f"phisave-app-{port}")


def _window_exe(hwnd: int) -> str:
    """窗口所属进程的可执行文件路径；拿不到返回空串。"""
    try:
        import ctypes
        from ctypes import wintypes

        user32 = ctypes.windll.user32
        kernel32 = ctypes.windll.kernel32
        pid = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
        if not pid.value:
            return ""
        # PROCESS_QUERY_LIMITED_INFORMATION：Win7+ 够用，权限要求最低
        h = kernel32.OpenProcess(0x1000, False, pid.value)
        if not h:
            return ""
        try:
            buf = ctypes.create_unicode_buffer(1024)
            size = wintypes.DWORD(1024)
            if kernel32.QueryFullProcessImageNameW(h, 0, buf, ctypes.byref(size)):
                return buf.value
            return ""
        finally:
            kernel32.CloseHandle(h)
    except Exception:
        return ""


def _enum_chromium_windows() -> dict[int, dict]:
    """当前可见的 Chromium 顶层窗口：``{hwnd: {"title": 标题, "exe": 进程路径}}``。

    注意 Electron 应用（QQ、微信、VS Code、钉钉…）的窗口类名同样是
    ``Chrome_WidgetWin_*``，所以光看类名不够，还得比对进程 exe 和标题。
    """
    if not _IS_WIN:
        return {}
    try:
        import ctypes
        from ctypes import wintypes

        user32 = ctypes.windll.user32
        out: dict[int, dict] = {}
        proto = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

        def cb(hwnd, _lparam):
            if not user32.IsWindowVisible(hwnd):
                return True
            cls = ctypes.create_unicode_buffer(64)
            if not user32.GetClassNameW(hwnd, cls, 64):
                return True
            if not cls.value.startswith("Chrome_WidgetWin_"):
                return True
            title = ctypes.create_unicode_buffer(256)
            user32.GetWindowTextW(hwnd, title, 256)
            out[int(hwnd)] = {"title": title.value, "exe": _window_exe(int(hwnd))}
            return True

        user32.EnumWindows(proto(cb), 0)
        return out
    except Exception:
        return {}


def _chrome_windows() -> set[int]:
    """当前所有可见的 Chromium 顶层窗口句柄。"""
    return set(_enum_chromium_windows())


def _wait_new_windows(
    before: set[int], exe: str = "", timeout: float = 30.0
) -> set[int] | None:
    """等独立窗口出现：返回新出现的窗口集合；超时返回 None。

    认窗口的条件：类名是 Chromium 的、句柄不在 ``before`` 里、进程 exe 就是刚启动
    的那个浏览器，并且标题已经变成页面标题（含 ``PhiSave``）——只看类名会把 QQ、
    微信这类 Electron 窗口当成自己的。标题一直没变（比如页面没加载出来）时，
    超时后只要进程对得上也认。

    超时给 30 秒：Chrome 第一次用新 profile 启动实测要 8 秒左右，机器慢或杀毒
    软件扫新目录时更久；等太短会误判失败，结果又去开一个默认浏览器的窗口。
    """
    if not _IS_WIN:
        return None
    base = os.path.basename(exe).lower() if exe else ""
    deadline = time.monotonic() + timeout
    candidates: set[int] = set()
    while time.monotonic() < deadline:
        for h, info in _enum_chromium_windows().items():
            if h in before:
                continue
            if base and os.path.basename(info.get("exe") or "").lower() != base:
                continue
            if "phisave" in (info.get("title") or "").lower():
                return {h}
            candidates.add(h)
        time.sleep(0.25)
    return candidates or None


def _open_app_window(url: str, port: int):
    """用浏览器的 ``--app`` 模式开独立窗口。

    成功返回新窗口的 HWND 集合（后面靠它判断窗口有没有关）；浏览器找不到 /
    窗口没起来返回 None，调用方退回默认浏览器。

    注意不能靠 Popen 的进程等窗口关闭：Edge / Chrome 的启动器进程把活交给主进程后
    几百毫秒就退了，所以这里改成盯窗口句柄。
    """
    exe = _find_app_browser()
    if not exe:
        _gui_log("no chromium browser found (Edge / Chrome / default browser)")
        return None
    profile = _app_profile_dir(port)
    try:
        os.makedirs(profile, exist_ok=True)
    except OSError as exc:
        _gui_log(f"cannot create profile dir {profile}: {exc}")
        return None
    before = _chrome_windows()
    args = _app_window_args(exe, url, profile)
    started = time.monotonic()
    try:
        kwargs = dict(
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        if _IS_WIN:
            kwargs["creationflags"] = 0x00000008  # DETACHED_PROCESS
        subprocess.Popen(args, **kwargs)
    except OSError as exc:
        _gui_log(f"launch failed: {exe}: {exc}")
        return None
    _gui_log(f"launched {exe} --app={url} profile={profile}")
    wins = _wait_new_windows(before, exe)
    if wins:
        _gui_log("app window up in %.1fs hwnds=%s" % (time.monotonic() - started, sorted(wins)))
    else:
        _gui_log("app window did not appear within %.0fs" % (time.monotonic() - started))
    return wins


def _wait_windows_close(wins: set[int], httpd):
    """等独立窗口全部关掉，然后停服务。"""
    try:
        while True:
            time.sleep(0.5)
            if not (_chrome_windows() & wins):
                break
        _gui_log("app window closed, stopping server")
        httpd.shutdown()
    except Exception:
        pass


def _remove_profile(port: int):
    """关窗后清掉这次用的临时浏览器配置目录。

    刚检测到窗口销毁时浏览器进程可能还在退出，目录会被占用导致删不干净，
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
