@echo off
chcp 65001 >nul
setlocal EnableExtensions
cd /d "%~dp0"

set "PY="

rem 依次尝试并实际验证每个候选解释器
py -3 -c "import sys; sys.exit(0 if sys.version_info>=(3,8) else 1)" >nul 2>nul && set "PY=py -3"
if not defined PY python -c "import sys; sys.exit(0 if sys.version_info>=(3,8) else 1)" >nul 2>nul && set "PY=python"
if not defined PY python3 -c "import sys; sys.exit(0 if sys.version_info>=(3,8) else 1)" >nul 2>nul && set "PY=python3"

if not defined PY (
  echo.
  echo   [X] 未找到可用的 Python 3。
  echo.
  echo   请先安装 Python 3.8 或更高版本：
  echo     https://www.python.org/downloads/
  echo   安装时请务必勾选 "Add Python to PATH"。
  echo.
  pause
  exit /b 1
)

echo.
echo   PhiSave 存档工坊正在启动...
echo.

%PY% -m phisave gui %*
if errorlevel 1 (
  echo.
  echo   启动失败（退出码 %errorlevel%），请把上面的错误信息反馈给作者。
  pause
)
