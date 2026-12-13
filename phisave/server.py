"""本地 Web 服务：把存档编辑器跑在 127.0.0.1 上。"""

from __future__ import annotations

import json
import mimetypes
import os
import secrets
import threading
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
        if not url:
            return self._error("请填写曲库地址或本地文件路径", 400)
        info = metaupdate.install(url)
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


def serve(port: int = 0, open_browser: bool = True):
    httpd = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    real_port = httpd.server_address[1]
    url = f"http://127.0.0.1:{real_port}/"
    print("\n  PhiSave 存档工坊")
    print(f"  → {url}\n")
    print("  按 Ctrl+C 退出\n")
    if open_browser:
        threading.Timer(0.6, lambda: _open(url)).start()
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        print("\n  已退出")
    finally:
        httpd.server_close()


def _open(url: str):
    try:
        import webbrowser
        webbrowser.open(url)
    except Exception:
        pass
