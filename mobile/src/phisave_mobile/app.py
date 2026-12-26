"""PhiSave 移动端入口（Android / iOS，BeeWare Toga + Briefcase）。

窗口里放一个原生 WebView（Android WebView / iOS WKWebView），加载本机
``http://127.0.0.1:<port>/`` 上的存档编辑器；界面还是 ``phisave/web`` 那一套。

移动端 WebView 没有文件选择与下载能力，所以服务以 ``mobile=True`` 启动：
界面会隐藏「打开本地文件 / 导出下载」，改成引导用 TapTap 云存档
（输入 sessionToken → 下载 → 编辑 → 上传）。

``mobile/src/phisave`` 是 ``tools/sync_mobile.py`` 从仓库根 ``phisave/``
复制过来的生成物（Briefcase 会把 sources 目录内容平铺到 app 根目录）。
"""

import threading

import toga

from phisave.server import create_server


class PhiSaveApp(toga.App):
    def startup(self):
        # 本地服务：只监听 127.0.0.1，随机端口，避免和其它应用冲突
        self.httpd = create_server(0, mobile=True)
        port = self.httpd.server_address[1]
        self._server = threading.Thread(
            target=self.httpd.serve_forever,
            name="phisave-http",
            daemon=True,
        )
        self._server.start()

        self.main_window = toga.MainWindow(title=self.formal_name)
        self.webview = toga.WebView(url=f"http://127.0.0.1:{port}/")
        self.main_window.content = self.webview
        self.main_window.show()

    def on_exit(self) -> bool:
        try:
            self.httpd.shutdown()
            self.httpd.server_close()
        except Exception:
            pass
        return True


def main():
    return PhiSaveApp()


if __name__ == "__main__":
    main().main_loop()
