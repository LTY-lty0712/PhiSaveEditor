"""版本号的唯一来源。

不要在别处再写版本字面量。下面这些地方都从这里派生：

- ``phisave.cloud.APP_VERSION``（LeanCloud 请求头里的客户端版本）
- ``phisave.server`` 的 ``Server:`` 响应头与 ``/api/config``
- CLI 的 ``--version``
- 浏览器界面页脚的 ``v1.1.0``
- C 版的 ``c/src/psversion.h``（由 ``tools/gen_version.py`` 生成）

``tests/test_version.py`` 会校验 C 版头文件与本文件一致，CI 上跑。
"""

__version__ = "1.11.0"
