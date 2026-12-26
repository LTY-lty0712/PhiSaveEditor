"""pytest 公共夹具与路径设置。

测试全部离线运行：不访问 LeanCloud，不读用户真实存档，
只用 ``samples/demo_game_record.dat``（伪造数据）和 ``selftest.make_save()``
现场构造的存档。
"""

import os
import sys
import threading
from http.server import ThreadingHTTPServer

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT not in sys.path:
    sys.path.insert(0, ROOT)

from phisave.model import SaveFile  # noqa: E402
from phisave.selftest import make_save  # noqa: E402

DEMO = os.path.join(ROOT, "samples", "demo_game_record.dat")


@pytest.fixture
def fresh_save() -> SaveFile:
    """一份现场构造的存档，不依赖任何外部文件。"""
    return make_save()


@pytest.fixture(scope="session")
def demo_bytes() -> bytes:
    with open(DEMO, "rb") as f:
        return f.read()


@pytest.fixture(scope="session")
def demo_path() -> str:
    return DEMO


@pytest.fixture
def demo_save(demo_bytes) -> SaveFile:
    return SaveFile.from_bytes(demo_bytes)


@pytest.fixture
def http_server():
    """在随机端口起一个本地服务，返回 (base_url, token)。"""
    from phisave import server

    httpd = server.create_server(0)
    thread = threading.Thread(target=httpd.serve_forever, daemon=True)
    thread.start()
    base = f"http://127.0.0.1:{httpd.server_address[1]}"
    try:
        yield base, server.TOKEN
    finally:
        httpd.shutdown()
        httpd.server_close()
        thread.join(timeout=5)


@pytest.fixture
def mobile_server():
    """移动端模式的服务：/api/config 应带 mobile=true。"""
    from phisave import server

    httpd = server.create_server(0, mobile=True)
    thread = threading.Thread(target=httpd.serve_forever, daemon=True)
    thread.start()
    base = f"http://127.0.0.1:{httpd.server_address[1]}"
    try:
        yield base, server.TOKEN
    finally:
        httpd.shutdown()
        httpd.server_close()
        thread.join(timeout=5)
