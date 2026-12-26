#!/usr/bin/env python3
"""把核心包 ``phisave/`` 同步到 ``mobile/src/phisave/``（移动端打包用）。

Briefcase 的 ``sources`` 目录内容会被平铺到 app 根目录，所以入口 ``app.py``
和核心包 ``phisave/`` 必须放在同一个 sources 目录（``mobile/src``）里。
``mobile/src/phisave`` 是生成物（已在 .gitignore 里忽略），改完 ``phisave/``
后跑一次本脚本；CI 打包前也会跑。

用法：
  python tools/sync_mobile.py          复制
  python tools/sync_mobile.py --check  只校验是否一致（CI 用）
"""
import filecmp
import os
import shutil
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "phisave")
DST = os.path.join(ROOT, "mobile", "src", "phisave")

SKIP_DIRS = {"__pycache__"}
SKIP_SUFFIX = (".pyc", ".pyo")


def _files(base: str) -> list:
    out = []
    for dirpath, dirnames, filenames in os.walk(base):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for name in filenames:
            if name.endswith(SKIP_SUFFIX):
                continue
            rel = os.path.relpath(os.path.join(dirpath, name), base)
            out.append(rel.replace(os.sep, "/"))
    return sorted(out)


def main(argv) -> int:
    check = "--check" in argv
    src_files = _files(SRC)
    if check:
        dst_files = _files(DST) if os.path.isdir(DST) else []
        missing = [f for f in src_files if f not in dst_files]
        extra = [f for f in dst_files if f not in src_files]
        changed = [
            f
            for f in src_files
            if f not in missing
            and not filecmp.cmp(
                os.path.join(SRC, f), os.path.join(DST, f), shallow=False
            )
        ]
        if missing or extra or changed:
            for f in missing:
                print(f"缺少: mobile/src/phisave/{f}")
            for f in extra:
                print(f"多余: mobile/src/phisave/{f}")
            for f in changed:
                print(f"不同: mobile/src/phisave/{f}")
            print("请运行 python tools/sync_mobile.py")
            return 1
        print(f"[OK] mobile/src/phisave 与 phisave 一致（{len(src_files)} 个文件）")
        return 0

    if os.path.isdir(DST):
        shutil.rmtree(DST)
    shutil.copytree(
        SRC,
        DST,
        ignore=shutil.ignore_patterns("__pycache__", "*.pyc", "*.pyo"),
    )
    print(f"[OK] 已同步 {len(src_files)} 个文件到 mobile/src/phisave")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
