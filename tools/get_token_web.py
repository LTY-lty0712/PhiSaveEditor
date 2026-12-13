#!/usr/bin/env python3
"""在 PC 上用浏览器完成 TapTap 授权，直接拿到 Phigros 的 sessionToken。

原理（OAuth 2.0 设备码流程，和电视上「用手机扫码登录」是同一套）：
  1. 脚本向 TapTap 申请一个设备码，拿到 user_code 和一个授权链接
  2. 你在浏览器里打开链接、输入 user_code、登录 TapTap 账号并确认
  3. 脚本轮询到授权结果，用 TapTap 凭证向 LeanCloud 换出 sessionToken

好处：不需要 iTunes 备份、不需要安卓设备、不需要抓包。
注意：只能用于你自己的账号。

用法：
  python tools/get_token_web.py            # 国服
  python tools/get_token_web.py --intl     # 国际服
"""

from __future__ import annotations

import base64
import hashlib
import hmac
import json
import os
import random
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid
import webbrowser

# ---------------------------------------------------------------------------
# 常量（与游戏内 TapTap SDK / LeanCloud 调用保持一致）
# ---------------------------------------------------------------------------

PROFILES = {
    False: {  # 国服
        "client_id": "rAK3FfdieFob2Nn8Am",
        "app_key": "Qr9AEqtuoSVS3zeD6iVbM4ZC0AtkJcQ89tywVyi0",
        "accounts": "https://accounts.tapapis.cn",
        "open_api": "https://open.tapapis.cn",
        "lc": "https://rak3ffdi.cloud.tds1.tapapis.cn",
    },
    True: {  # 国际服
        "client_id": "kviehleldgxsagpozb",
        "app_key": "tG9CTm0LDD736k9HMM9lBZrbeBGRmUkjSfNLDNib",
        "accounts": "https://accounts.tapapis.com",
        "open_api": "https://open.tapapis.com",
        "lc": "https://kviehlel.cloud.ap-sg.tapapis.com",
    },
}

UA = "UnityPlayer/2021.3.0f1 (UnityWebRequest/1.0, libcurl/7.80.0-DEV)"
TAPSDK_VERSION = "2.1"


# ---------------------------------------------------------------------------
# HTTP
# ---------------------------------------------------------------------------

def http_json(method: str, url: str, form: dict | None = None,
              headers: dict | None = None, raw: bytes | None = None,
              timeout: int = 20) -> tuple[int, dict]:
    h = {"User-Agent": UA, "Accept": "application/json"}
    h.update(headers or {})

    if raw is not None:
        body = raw
    elif form is not None:
        body = urllib.parse.urlencode({k: str(v) for k, v in form.items()}).encode()
        h.setdefault("Content-Type", "application/x-www-form-urlencoded")
    else:
        body = None

    req = urllib.request.Request(url, data=body, headers=h, method=method)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return resp.status, json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as exc:
        text = exc.read().decode("utf-8", "replace")
        try:
            return exc.code, json.loads(text)
        except Exception:
            return exc.code, {"_raw": text}


# ---------------------------------------------------------------------------
# 签名
# ---------------------------------------------------------------------------

def md5_hex(s: str) -> str:
    return hashlib.md5(s.encode()).hexdigest()


def lc_sign(app_key: str) -> str:
    ts = int(time.time() * 1000)
    return f"{md5_hex(f'{ts}{app_key}')},{ts}"


def mac_authorization(kid: str, mac_key: str, algorithm: str,
                      method: str, url: str, port: str = "443") -> str:
    rest = url.split("//", 1)[1]
    host, _, path = rest.partition("/")
    uri = "/" + path          # 含 query
    ts = int(time.time())
    nonce = str(random.randint(0, 2147483647))
    normalized = f"{ts}\n{nonce}\n{method}\n{uri}\n{host}\n{port}\n\n"

    algo = hashlib.sha256 if algorithm == "hmac-sha-256" else hashlib.sha1
    digest = hmac.new(mac_key.encode(), normalized.encode(), algo).digest()
    mac = base64.b64encode(digest).decode()
    return f'id="{kid}",ts="{ts}",nonce="{nonce}",mac="{mac}"'


# ---------------------------------------------------------------------------
# 主流程
# ---------------------------------------------------------------------------

def _info(device_id: str) -> str:
    """info 参数必须是 JSON 字符串，不能是 Python 字典的 repr。"""
    return json.dumps({"device_id": device_id}, separators=(",", ":"))


def request_device_code(cfg: dict, device_id: str) -> dict:
    st, res = http_json(
        "POST", f"{cfg['accounts']}/oauth2/v1/device/code",
        form={
            "client_id": cfg["client_id"],
            "response_type": "device_code",
            "scope": "public_profile",
            "version": TAPSDK_VERSION,
            "platform": "unity",
            "info": _info(device_id),
        },
    )
    if st != 200 or not res.get("success") or not res.get("data"):
        raise RuntimeError(f"申请设备码失败（HTTP {st}）：{json.dumps(res, ensure_ascii=False)[:300]}")
    return res["data"]


def poll_token(cfg: dict, device_id: str, device_code: str,
               interval: int, expires_in: int, debug: bool = False) -> dict:
    start = time.time()
    deadline = start + max(expires_in, 30)
    interval = max(int(interval or 2), 2)
    total = int(deadline - start)
    last_code = ""
    last_note = ""
    last_state = ""
    seen_codes: set[str] = set()
    attempts = 0
    last_report = 0.0

    while time.time() < deadline:
        attempts += 1
        try:
            st, res = http_json(
                "POST", f"{cfg['accounts']}/oauth2/v1/token",
                form={
                    "grant_type": "device_token",
                    "client_id": cfg["client_id"],
                    "secret_type": "hmac-sha-1",
                    "code": device_code,
                    "version": "1.0",
                    "platform": "unity",
                    "info": _info(device_id),
                },
            )
        except Exception as exc:
            # 网络抖动不该让整个流程崩掉
            if debug:
                print(f"\n  [debug] #{attempts} 请求异常：{type(exc).__name__}: {exc}")
            time.sleep(interval)
            continue

        # 每次响应都落一份日志（不打屏），出问题时好定位
        line = f"#{attempts} HTTP {st} {json.dumps(res, ensure_ascii=False)}"
        if debug:
            print(f"\n  [debug] {line[:300]}")
        try:
            with open("debug.log", "a", encoding="utf-8") as f:
                f.write(line + "\n")
        except Exception:
            pass

        body = res.get("data") if isinstance(res.get("data"), dict) else {}

        # 授权成功的判定：只要拿到 MAC 凭证就算成功，不限定状态码
        # （TapTap 各接口的返回结构不统一，错误响应里不会有 kid/mac_key）
        if body.get("kid") or body.get("mac_key") or body.get("sessionToken"):
            print()
            return body
        if st in (200, 201) and body and not body.get("error") and res.get("success"):
            print()
            return body

        code = str(body.get("error") or res.get("error") or "")
        desc = str(body.get("error_description") or res.get("error_description") or "")
        last_code = code or last_code
        if desc:
            last_note = desc

        # TapTap 把「还没扫」和「已打开页面待确认」分成两个状态，
        # 两个都属于「继续等」，不能当错误处理
        if code in ("authorization_pending", "authorization_waiting"):
            if attempts == 1:
                print("\n  · 已发起授权请求，等待你在浏览器里确认...")
            elif code == "authorization_waiting" and last_state != code:
                print("\n  · 检测到授权页面已打开，等你点确认...")
            last_state = code
        elif code == "slow_down":
            interval = min(interval + 2, 8)
        elif code in ("expired_token", "invalid_grant"):
            raise RuntimeError("授权码已过期，请重新运行一次")
        elif code == "access_denied":
            raise RuntimeError("你取消了授权，请重新运行一次")
        elif code:
            # 其它未知状态：记下来但继续等，避免因为一个新状态码就整条流程作废
            if code not in seen_codes:
                seen_codes.add(code)
                print(f"\n  · 服务端返回未知状态：{code}（继续等待，如需排查请保留 debug.log）")

        waited = int(time.time() - start)
        print(f"\r  等待授权中... {waited}s / {total}s ", end="", flush=True)

        # 每 15 秒给一条诊断信息，方便判断到底卡在哪
        if waited - last_report >= 15:
            last_report = waited
            state = last_code or "无明确状态"
            extra = f"，{last_note[:60]}" if last_note else ""
            print(f"\n  · 第 {attempts} 次查询仍无结果（{state}{extra}）")

        time.sleep(interval)

    print()
    raise RuntimeError(f"等待超时（已查询 {attempts} 次，最后状态：{last_code or '未知'}），请重新运行一次")


def get_profile(cfg: dict, token: dict) -> dict:
    scope = str(token.get("scope") or "")
    kind = "profile" if "public_profile" in scope else "basic-info"
    url = f"{cfg['open_api']}/account/{kind}/v1?client_id={cfg['client_id']}"

    auth = mac_authorization(
        kid=token["kid"],
        mac_key=token["mac_key"],
        algorithm=token.get("mac_algorithm") or "hmac-sha-1",
        method="GET",
        url=url,
    )
    st, res = http_json("GET", url, headers={"Authorization": "MAC " + auth})
    if st != 200 or not res.get("data"):
        raise RuntimeError(f"获取 TapTap 资料失败（HTTP {st}）：{json.dumps(res, ensure_ascii=False)[:300]}")
    return res["data"]


def exchange_session(cfg: dict, profile: dict, token: dict) -> dict:
    auth_data = {**profile, **token}
    payload = json.dumps({"authData": {"taptap": auth_data}}, ensure_ascii=False).encode()

    st, res = http_json(
        "POST", f"{cfg['lc']}/1.1/users",
        raw=payload,
        headers={
            "X-LC-Id": cfg["client_id"],
            "X-LC-Sign": lc_sign(cfg["app_key"]),
            "Content-Type": "application/json",
        },
    )
    if st not in (200, 201) or not res.get("sessionToken"):
        raise RuntimeError(f"换取 sessionToken 失败（HTTP {st}）：{json.dumps(res, ensure_ascii=False)[:300]}")
    return res


def main() -> int:
    intl = "--intl" in sys.argv
    cfg = PROFILES[intl]

    # 每次运行重新记录，避免日志越滚越大
    try:
        if os.path.exists("debug.log"):
            os.remove("debug.log")
    except Exception:
        pass

    print()
    print("  TapTap 浏览器授权 · 获取 Phigros sessionToken")
    print("  " + "-" * 46)
    print(f"  服务器：{'国际服' if intl else '国服'}")
    print()

    device_id = uuid.uuid4().hex
    info = request_device_code(cfg, device_id)

    user_code = info["user_code"]
    verify_url = info.get("verification_url") or "https://accounts.taptap.cn/device"
    qr_url = info.get("qrcode_url") or verify_url
    interval = int(info.get("interval") or 1)
    expires_in = int(info.get("expires_in") or 300)

    print("  已生成授权码，请在浏览器里完成登录：")
    print()
    print(f"     授权码：  {user_code}")
    print()
    print(f"     地址：    {verify_url}")
    print(f"     扫码版：  {qr_url}")
    print()
    print("  步骤：打开上面的地址 → 输入授权码（或直接用手机扫码）")
    print("        → 登录你的 TapTap 账号 → 点确认")
    print()

    try:
        if "--no-browser" in sys.argv:
            raise RuntimeError("skip")
        webbrowser.open(qr_url)
        print("  已尝试自动打开浏览器。没弹出来的话，手动复制上面的地址。")
    except Exception:
        print("  请手动复制上面的地址到浏览器打开。")
    print()

    token = poll_token(cfg, device_id, info["device_code"], interval, expires_in,
                       debug="--debug" in sys.argv)
    print("  ✓ 授权成功，正在换取存档凭证...")

    profile = get_profile(cfg, token)
    user = exchange_session(cfg, profile, token)

    nickname = user.get("nickname") or profile.get("name") or "(未知)"
    token_str = user["sessionToken"]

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
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("\n\n  已取消\n")
        sys.exit(130)
    except Exception as exc:
        print(f"\n\n  [X] {exc}\n")
        sys.exit(1)
