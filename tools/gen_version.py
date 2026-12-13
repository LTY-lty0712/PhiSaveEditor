#!/usr/bin/env python3
"""从 phisave/_version.py 生成 c/src/psversion.h。

版本号的唯一来源是 phisave/_version.py，C 版头文件是它的派生物。
改版本号后跑一次本脚本，再把两个文件一起提交。

用法：python tools/gen_version.py [--check]
      --check  只校验不写入，不一致时返回码 1（CI 用）
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "phisave", "_version.py")
DST = os.path.join(ROOT, "c", "src", "psversion.h")

TEMPLATE = """\
/* psversion.h - 自动生成，请勿手改。
 *
 * 版本号的唯一来源是 phisave/_version.py，
 * 修改后运行 `python tools/gen_version.py` 重新生成本文件。
 * tests/test_version.py 会校验两者一致。
 */
#ifndef PSVERSION_H
#define PSVERSION_H

#define PS_VERSION   "{v}"
#define PS_VERSION_W L"{v}"

#endif /* PSVERSION_H */
"""


def read_version() -> str:
    with open(SRC, encoding="utf-8") as f:
        text = f.read()
    m = re.search(r'^__version__\s*=\s*"([^"]+)"', text, re.M)
    if not m:
        raise SystemExit(f"无法从 {SRC} 解析 __version__")
    return m.group(1)


def _utf8_stdout() -> None:
    """Windows 控制台默认 cp1252，打印中文会 UnicodeEncodeError。"""
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass


def main(argv: list) -> int:
    _utf8_stdout()
    version = read_version()
    body = TEMPLATE.format(v=version)

    check = "--check" in argv
    if check:
        try:
            with open(DST, encoding="utf-8") as f:
                current = f.read()
        except FileNotFoundError:
            print(f"[X] 缺少 {DST}，请运行 python tools/gen_version.py")
            return 1
        if current.replace("\r\n", "\n") != body:
            print("[X] c/src/psversion.h 与 phisave/_version.py 不一致")
            print(f"    期望版本 {version}，请运行 python tools/gen_version.py")
            return 1
        print(f"[OK] 版本一致：{version}")
        return 0

    with open(DST, "w", encoding="utf-8", newline="\n") as f:
        f.write(body)
    print(f"[OK] 已写入 {os.path.relpath(DST, ROOT)}（版本 {version}）")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
