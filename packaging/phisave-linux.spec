# -*- mode: python ; coding: utf-8 -*-
"""PyInstaller Linux 单文件构建。

    pyinstaller --noconfirm packaging/phisave-linux.spec

产物：dist/PhiSave（Linux x86_64 单文件，带参数时按 CLI 子命令走）。
界面文件和曲库是运行时资源，必须显式带上，否则程序起来找不到 web/。
"""

import os

ROOT = os.path.dirname(SPECPATH)          # SPECPATH 是 packaging/ 目录

a = Analysis(
    [os.path.join(ROOT, "tools", "phisave_gui.py")],
    pathex=[ROOT],
    binaries=[],
    datas=[
        (os.path.join(ROOT, "phisave", "web"), "phisave/web"),
        (os.path.join(ROOT, "phisave", "data"), "phisave/data"),
    ],
    hiddenimports=[],
    hookspath=[],
    hooksconfig={},
    runtime_hooks=[],
    # 用不到的东西别打进来。注意别动 email / http / urllib ——
    # http.server 依赖 email.parser，砍了服务直接起不来。
    excludes=["tkinter", "unittest", "pydoc", "doctest", "pdb",
              "lib2to3", "distutils", "setuptools", "pip"],
    noarchive=False,
    optimize=0,
)

pyz = PYZ(a.pure)

exe = EXE(
    pyz,
    a.scripts,
    a.binaries,
    a.datas,
    [],
    name="PhiSave",
    debug=False,
    bootloader_ignore_signals=False,
    strip=False,
    upx=False,
    upx_exclude=[],
    runtime_tmpdir=None,
    # Linux 没有“窗口子系统”概念，保留控制台输出让 --version / info 等 CLI 子命令可用；
    # 从 .desktop 启动时 Terminal=false 不会弹终端。
    console=True,
    disable_windowed_traceback=False,
    argv_emulation=False,
    target_arch=None,
    codesign_identity=None,
    entitlements_file=None,
)
