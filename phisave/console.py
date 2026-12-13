"""控制台编码兜底。

Windows 的默认控制台编码是 cp936 / cp1252，直接 ``print`` 中文会抛
``UnicodeEncodeError``（英文版 Windows 上是 cp1252，连「版本」两个字都打不出来）。
CI 里就是被这个坑掉的，所以在所有会往终端写中文的入口先调一次。
"""

from __future__ import annotations

import sys


def setup_utf8() -> None:
    """把 stdout / stderr 切到 UTF-8；失败就退化成替换字符，绝不再抛异常。"""
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            # 不是 TextIOWrapper（比如被重定向到别的对象）时忽略
            pass
