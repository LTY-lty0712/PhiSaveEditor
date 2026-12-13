"""PyInstaller 便携版入口。

双击（无参数）直接开界面；带参数时按命令行子命令走。

exe 是 windowed 构建，默认没有 stdout。带参数运行时尝试附着到父控制台
（AttachConsole），这样在 cmd / PowerShell 里 `PhiSave-Portable.exe info x.dat`
能直接看到输出；附着失败也不影响 `dump -o` / `apply -o` 这类写文件的子命令。
"""
import sys


def _attach_console():
    """windowed 进程没有控制台，附着到调用者的控制台。失败就算了。"""
    if sys.stdout is not None:
        return
    try:
        import ctypes

        if not ctypes.windll.kernel32.AttachConsole(-1):  # ATTACH_PARENT_PROCESS
            return
        sys.stdout = open("CONOUT$", "w", encoding="utf-8", errors="replace")
        sys.stderr = sys.stdout
        sys.stdin = open("CONIN$", "r", encoding="utf-8", errors="replace")
    except Exception:
        pass


def main():
    from phisave.cli import main as cli_main

    argv = sys.argv[1:]
    if argv:
        _attach_console()
        return cli_main(argv)
    return cli_main(["gui"])


if __name__ == "__main__":
    sys.exit(main())
