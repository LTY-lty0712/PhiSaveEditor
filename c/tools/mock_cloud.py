"""本地 mock LeanCloud：验证 C 版云存档「新建 / 更新」两条上传分支。
不连真实 TapTap / LeanCloud。用法：python .tmp_mock_cloud.py <exe路径>"""
import http.server
import json
import os
import socketserver
import subprocess
import sys
import threading

PORT = 8798
BASE = f"http://127.0.0.1:{PORT}"
state = {"requests": [], "blob": b""}


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def _send(self, code, obj=None, raw=None, ctype="application/json"):
        data = raw if raw is not None else (json.dumps(obj).encode() if obj is not None else b"")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        if data:
            self.wfile.write(data)

    def _body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(n) if n else b""

    def do_GET(self):
        state["requests"].append(("GET", self.path))
        if self.path == "/files/file1":
            return self._send(200, raw=state["blob"], ctype="application/octet-stream")
        if self.path == "/1.1/users/me":
            return self._send(200, {"objectId": "user123", "nickname": "MockTester"})
        if self.path.startswith("/1.1/classes/_GameSave?"):
            return self._send(200, {"results": []})
        self._send(404, {"error": "not found"})

    def do_PUT(self):
        body = self._body()
        state["requests"].append(("PUT", self.path))
        if self.path.endswith("/uploads/up1/1"):
            state["blob"] = body
            return self._send(200, {"etag": "etag1"})
        if self.path.startswith("/1.1/classes/_GameSave/"):
            return self._send(200, {"updatedAt": "2026-12-19T00:00:00.000Z"})
        self._send(404, {"error": "not found"})

    def do_POST(self):
        body = self._body()
        state["requests"].append(("POST", self.path))
        if self.path == "/1.1/fileTokens":
            return self._send(200, {
                "url": BASE + "/files/file1",
                "bucket": "bkt",
                "key": "k1",
                "token": "tok",
                "upload_url": BASE + "/up",
                "objectId": "fileObj1",
            })
        if self.path.startswith("/up/buckets/") and self.path.endswith("/uploads"):
            return self._send(200, {"uploadId": "up1"})
        if self.path.startswith("/up/buckets/") and self.path.endswith("/uploads/up1"):
            return self._send(200, {"key": "k1", "hash": "h1"})
        if self.path == "/1.1/fileCallback":
            return self._send(200, {"result": True})
        if self.path == "/1.1/classes/_GameSave":
            txt = body.decode("utf-8", "replace")
            if "user_fail" in txt:
                return self._send(500, {"error": "mock boom"})
            if "user_noid" in txt:
                return self._send(201, {})
            return self._send(201, {"objectId": "newSaveObj1",
                                    "createdAt": "2026-12-19T00:00:00.000Z"})
        self._send(404, {"error": "not found"})


class Srv(socketserver.ThreadingTCPServer):
    allow_reuse_address = True

    def handle_error(self, *a):
        pass


def main():
    # exe 的输出是 UTF-8 中文；Windows 控制台默认 cp1252，不重设会在解码 / 打印时炸
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass
    exe = sys.argv[1] if len(sys.argv) > 1 else r"C:\Temp\t_cloud_create.exe"
    srv = Srv(("127.0.0.1", PORT), H)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        r = subprocess.run([exe], capture_output=True, timeout=90)
        out = (r.stdout or b"").decode("utf-8", "replace").strip()
        err = (r.stderr or b"").decode("utf-8", "replace").strip()
        print(out)
        if err:
            print("stderr:", err)
        posts = [p for m, p in state["requests"] if m == "POST"]
        puts = [p for m, p in state["requests"] if m == "PUT"]
        gets = [p for m, p in state["requests"] if m == "GET"]
        print("POST paths:", [p for p in posts if "_GameSave" in p])
        print("PUT _GameSave:", [p for p in puts if "_GameSave" in p])
        print("GET verify:", [p for p in gets if "/files/" in p])
        ok = (r.returncode == 0
              and posts.count("/1.1/classes/_GameSave") >= 3   # 新建 + 500 + 无 id
              and "/1.1/classes/_GameSave/oldSaveObj" in puts
              and gets.count("/files/file1") == 2)             # 只有两条成功路径回读
        print("mock check:", "OK" if ok else "MISMATCH")
        sys.exit(0 if ok else 1)
    finally:
        srv.shutdown()


if __name__ == "__main__":
    main()
