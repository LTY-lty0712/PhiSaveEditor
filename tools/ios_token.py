#!/usr/bin/env python3
"""从 iTunes / Finder 的本地备份里提取 Phigros 的 sessionToken。

用途：iPhone / iPad 没越狱时，没法像安卓那样直接读 .userdata。
      但本地备份里存着 app 沙盒的完整副本，可以从中捞出来。

前提：
  1. iPhone 上已经在 Phigros 里登录 TapTap 账号，并成功同步过一次云存档
  2. 用 iTunes（或爱思助手）做过一次「不加密」的本地备份
     —— 加密备份的话 Manifest.db 和文件内容都是密文，本脚本打不开

用法：
  python tools/ios_token.py                  # 自动找备份目录
  python tools/ios_token.py "D:\\Backup"      # 手动指定备份根目录
"""

from __future__ import annotations

import json
import os
import re
import sqlite3
import sys

APP_DOMAIN_HINTS = ("pigeongames", "phigros")
TARGET_NAME = ".userdata"

# 各版本 iTunes / 爱思助手可能用的备份根目录
CANDIDATE_ROOTS = [
    os.path.expandvars(r"%APPDATA%\Apple Computer\MobileSync\Backup"),
    os.path.expandvars(r"%USERPROFILE%\Apple\MobileSync\Backup"),
    os.path.expandvars(r"%USERPROFILE%\AppData\Roaming\Apple Computer\MobileSync\Backup"),
    r"C:\Program Files\Common Files\Apple\Mobile Device Support\Backup",
    os.path.expandvars(r"%APPDATA%\i4\Backup"),
    os.path.expandvars(r"%ProgramData%\i4\Backup"),
]


def find_backup_roots(explicit: str | None) -> list[str]:
    if explicit:
        p = os.path.abspath(explicit)
        if not os.path.isdir(p):
            print(f"[!] 指定的目录不存在：{p}")
            return []
        # 允许直接指到某个 UDID 目录，也允许指到存放多个备份的根目录
        if os.path.isfile(os.path.join(p, "Manifest.db")):
            return [p]
        subs = [
            os.path.join(p, name)
            for name in os.listdir(p)
            if os.path.isfile(os.path.join(p, name, "Manifest.db"))
        ]
        if subs:
            return subs
        print(f"[!] 这个目录里没有找到 Manifest.db：{p}")
        return []

    found = []
    for root in CANDIDATE_ROOTS:
        if os.path.isdir(root):
            for name in os.listdir(root):
                sub = os.path.join(root, name)
                if os.path.isfile(os.path.join(sub, "Manifest.db")):
                    found.append(sub)
    return found


def scan_manifest(backup_dir: str) -> list[tuple[str, str, str]]:
    """返回 [(fileID, domain, relativePath)]，只保留 Phigros 的文件。"""
    db = os.path.join(backup_dir, "Manifest.db")
    try:
        conn = sqlite3.connect(f"file:{db}?mode=ro", uri=True)
    except sqlite3.Error as exc:
        print(f"[!] 打不开 Manifest.db：{exc}")
        return []

    try:
        # 在 SQL 里先过滤，备份动辄几十万条，全表拉回来太占内存
        rows = conn.execute(
            "SELECT fileID, domain, relativePath FROM Files "
            "WHERE lower(domain) LIKE '%pigeongames%' "
            "   OR lower(domain) LIKE '%phigros%' "
            "   OR lower(relativePath) LIKE '%pigeongames%'"
        ).fetchall()
    except sqlite3.DatabaseError as exc:
        print(f"[!] Manifest.db 读取失败（很可能是加密备份）：{exc}")
        print("    请在 iTunes 里取消勾选「给本地备份加密」后重新备份一次。")
        conn.close()
        return []
    finally:
        try:
            conn.close()
        except Exception:
            pass

    hits = []
    for file_id, domain, rel in rows:
        d = (domain or "").lower()
        r = (rel or "").lower()
        if any(h in d or h in r for h in APP_DOMAIN_HINTS):
            hits.append((file_id, domain, rel))
    return hits


def blob_path(backup_dir: str, file_id: str) -> str:
    return os.path.join(backup_dir, file_id[:2], file_id)


def extract_token(raw: bytes) -> str | None:
    """从 .userdata 的 JSON 里取 sessionToken。"""
    text = raw.decode("utf-8", "ignore")
    # 优先按 JSON 解析
    try:
        obj = json.loads(text)
        if isinstance(obj, dict):
            tok = obj.get("sessionToken") or obj.get("session_token")
            if isinstance(tok, str) and tok:
                return tok
    except Exception:
        pass
    # 兜底：正则直接抓
    m = re.search(r'"sessionToken"\s*:\s*"([^"]+)"', text)
    if m:
        return m.group(1)
    # 整份文件就是个裸 token 的情况
    s = text.strip()
    if s.startswith("r:") and len(s) > 20 and "\n" not in s:
        return s
    return None


def main() -> int:
    explicit = sys.argv[1] if len(sys.argv) > 1 else None
    roots = find_backup_roots(explicit)

    if not roots:
        print("[!] 没找到 iTunes 本地备份。")
        print()
        print("    请先做一次备份：")
        print("      iTunes / 设备 / 摘要 / 立即备份")
        print("      注意：不要勾选「给本地备份加密」")
        print()
        print("    如果备份在别的位置，可以手动指定：")
        print("      python tools/ios_token.py \"D:\\你的备份目录\"")
        return 1

    print(f"找到 {len(roots)} 个备份：")
    for r in roots:
        print(f"  - {r}")
    print()

    for backup in roots:
        print(f"===== 扫描 {os.path.basename(backup)} =====")
        hits = scan_manifest(backup)
        if not hits:
            print("  这个备份里没有 Phigros 的数据。")
            continue

        print(f"  Phigros 相关文件 {len(hits)} 个，开始逐个检查...")
        token = None
        for file_id, domain, rel in hits:
            path = blob_path(backup, file_id)
            if not os.path.isfile(path):
                continue
            size = os.path.getsize(path)
            if size > 512 * 1024:      # .userdata 很小，跳过大的资源文件
                continue
            with open(path, "rb") as f:
                raw = f.read()
            token = extract_token(raw)
            if token:
                print(f"\n  命中文件：{domain}/{rel}")
                break

        if token:
            print("\n" + "=" * 60)
            print("  你的 sessionToken：")
            print()
            print(f"  {token}")
            print()
            print("=" * 60)
            print()
            print("  复制上面 r: 开头的整串，填进 PhiSave 的「连接云存档」。")
            print("  这串等于你的账号凭证，别发给任何人。")
            return 0

        print("  找到了 Phigros 文件，但里面没有 sessionToken。")
        print("  可能原因：游戏里还没登录 TapTap 账号，或备份是加密的。")

    print()
    print("[-] 所有备份都没提取到 token。")
    print("    建议：在游戏里确认已登录并成功同步过，再重新做一次不加密备份。")
    return 1


if __name__ == "__main__":
    sys.exit(main())
