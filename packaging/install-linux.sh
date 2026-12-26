#!/usr/bin/env bash
# 把 PhiSave 安装到当前用户目录（不需要 root）：
#
#   ./packaging/install-linux.sh                    # 装一个指向本仓库的启动脚本
#   ./packaging/install-linux.sh dist/PhiSave       # 装单文件可执行程序
#
# 安装位置遵循 XDG：~/.local/bin/phisave、~/.local/share/applications/phisave.desktop、
# ~/.local/share/icons/hicolor/256x256/apps/phisave.png
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(dirname "$HERE")"
BIN_DIR="${XDG_BIN_HOME:-$HOME/.local/bin}"
DATA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}"
APP_DIR="$DATA_DIR/applications"
ICON_DIR="$DATA_DIR/icons/hicolor/256x256/apps"

mkdir -p "$BIN_DIR" "$APP_DIR" "$ICON_DIR"

SRC="${1:-}"
if [ -n "$SRC" ] && [ -f "$SRC" ]; then
  install -m 755 "$SRC" "$BIN_DIR/phisave"
  echo "已安装可执行文件：$BIN_DIR/phisave"
else
  cat > "$BIN_DIR/phisave" <<EOF
#!/usr/bin/env bash
exec "$ROOT/start.sh" "\$@"
EOF
  chmod +x "$BIN_DIR/phisave"
  echo "已安装启动脚本：$BIN_DIR/phisave → $ROOT/start.sh"
fi

install -m 644 "$HERE/phisave.png" "$ICON_DIR/phisave.png"
sed "s|@EXEC@|$BIN_DIR/phisave|g" "$HERE/phisave.desktop" > "$APP_DIR/phisave.desktop"
chmod 644 "$APP_DIR/phisave.desktop"
command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$APP_DIR" >/dev/null 2>&1 || true

echo "桌面入口：$APP_DIR/phisave.desktop"
echo "如果 $BIN_DIR 不在 PATH 里，请把它加进 PATH，或在桌面应用菜单里搜 PhiSave。"
