#!/usr/bin/env bash
# PhiSave 启动脚本（Linux / macOS）
#   ./start.sh              启动界面（优先 Edge/Chrome 独立窗口，找不到就用默认浏览器）
#   ./start.sh --no-browser 只起本地服务，不打开窗口
#   ./start.sh --mobile     按移动端界面预览
set -euo pipefail
cd "$(dirname "$0")"

PY=""
for cand in python3 python; do
  if command -v "$cand" >/dev/null 2>&1; then PY="$cand"; break; fi
done
if [ -z "$PY" ]; then
  echo "未找到 Python 3，请先安装 Python 3.8 或更高版本" >&2
  exit 1
fi

exec "$PY" -m phisave gui "$@"
