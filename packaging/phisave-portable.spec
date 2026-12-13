# -*- mode: python ; coding: utf-8 -*-
"""PyInstaller 单文件便携版。

    pyinstaller --noconfirm packaging/phisave-portable.spec

产物：dist/PhiSave-Portable.exe（双击开界面，带参数时按 CLI 子命令走）。
界面文件和曲库是运行时资源，必须显式带上，否则 exe 起来找不到 web/。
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
    name="PhiSave-Portable",
    debug=False,
    bootloader_ignore_signals=False,
    strip=False,
    upx=False,
    upx_exclude=[],
    runtime_tmpdir=None,
    console=False,          # 双击不弹黑框
    disable_windowed_traceback=False,
    argv_emulation=False,
    target_arch=None,
    codesign_identity=None,
    entitlements_file=None,
)
