#!/usr/bin/env python3
"""在 PC 上用浏览器完成 TapTap 授权，直接拿到 Phigros 的 sessionToken。

原理（OAuth 2.0 设备码流程，和电视上「用手机扫码登录」是同一套）：
  1. 脚本向 TapTap 申请一个设备码，拿到 user_code 和一个授权链接
  2. 你在浏览器里打开链接、输入 user_code、登录 TapTap 账号并确认
  3. 脚本轮询到授权结果，用 TapTap 凭证向 LeanCloud 换出 sessionToken

具体实现在 ``phisave/taptap.py``；日常使用也可以直接在图形界面里点
「连接云存档 → TapTap 登录获取」，或者跑 ``phisave login``。

注意：只能用于你自己的账号。

用法：
  python tools/get_token_web.py            # 国服
  python tools/get_token_web.py --intl     # 国际服
"""

from __future__ import annotations

import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if ROOT not in sys.path:
    sys.path.insert(0, ROOT)

from phisave import taptap  # noqa: E402


def main() -> int:
    intl = "--intl" in sys.argv
    no_browser = "--no-browser" in sys.argv

    print()
    print("  TapTap 浏览器授权 · 获取 Phigros sessionToken")
    print("  " + "-" * 46)
    print(f"  服务器：{'国际服' if intl else '国服'}")
    print()

    def on_code(info):
        print("  已生成授权码，请在浏览器里完成登录：")
        print()
        print(f"     授权码：  {info['user_code']}")
        print()
        print(f"     地址：    {info['verify_url']}")
        print(f"     扫码版：  {info['qr_url']}")
        print()
        print("  步骤：打开上面的地址 → 输入授权码（或直接用手机扫码）")
        print("        → 登录你的 TapTap 账号 → 点确认")
        print()
        if no_browser:
            print("  请手动复制上面的地址到浏览器打开。")
        else:
            print("  已尝试自动打开浏览器。没弹出来的话，手动复制上面的地址。")
        print()

    last = {"t": -1.0}

    def on_tick(elapsed, total, state, msg):
        if last["t"] >= 0 and elapsed - last["t"] < 5:
            return
        last["t"] = elapsed
        note = "已打开授权页面，等确认…" if state == "waiting" else "等待授权中…"
        print(f"\r  {note} {int(elapsed)}s / {int(total)}s ", end="", flush=True)

    try:
        result = taptap.login(
            intl=intl,
            open_browser=not no_browser,
            on_code=on_code,
            on_tick=on_tick,
        )
    except KeyboardInterrupt:
        print("\n\n  已取消\n")
        return 130
    except taptap.TapTapError as exc:
        print(f"\n\n  [X] {exc}\n")
        return 1

    print()
    print("  ✓ 授权成功")
    nickname = result["nickname"] or "(未知)"
    token_str = result["token"]

    print()
    print("  " + "=" * 58)
    print(f"  账号：{nickname}")
    print()
    print("  你的 sessionToken：")
    print()
    print(f"  {token_str}")
    print()
    print("  " + "=" * 58)
    print()
    print("  复制上面 r: 开头的整串，填进 PhiSave 的「连接云存档」。")
    print()

    out = "sessionToken.txt"
    try:
        with open(out, "w", encoding="utf-8") as f:
            f.write(token_str + "\n")
        print(f"  （已同时保存到 {out}，用完记得删掉）")
    except Exception:
        pass

    print()
    print("  这串等于你的账号凭证，别发给任何人。")
    print()
    return 0


if __name__ == "__main__":
    sys.exit(main())
