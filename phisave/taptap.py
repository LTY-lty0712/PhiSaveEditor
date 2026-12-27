"""TapTap 账号登录（OAuth 2.0 设备码流程）→ 换取 LeanCloud sessionToken。

和 C 版 ``c/src/pstaptap.c``、``tools/get_token_web.py`` 是同一套流程：
  1. 向 TapTap 申请设备码，拿到 ``user_code`` 和授权链接
  2. 用户在浏览器里打开链接、输入授权码、登录 TapTap 账号并确认
  3. 轮询到 TapTap 凭证（``kid`` / ``mac_key``），用 MAC 签名取账号资料
  4. 用资料 + 凭证向 LeanCloud 的 ``users`` 接口换出 ``sessionToken``

只用于登录自己的账号；``sessionToken`` 只在本地内存里使用，不落盘。
"""

from __future__ import annotations

import base64
import hashlib
import hmac
import json
import random
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid

# 国服 / 国际服的 TapTap 与 LeanCloud 配置（与游戏内 SDK 保持一致）
PROFILES = {
    False: {  # 国服
        "client_id": "rAK3FfdieFob2Nn8Am",
        "app_key": "Qr9AEqtuoSVS3zeD6iVbM4ZC0AtkJcQ89tywVyi0",
        "accounts": "https://accounts.tapapis.cn",
        "open_api": "https://open.tapapis.cn",
        "lc": "https://rak3ffdi.cloud.tds1.tapapis.cn",
        "device_url": "https://accounts.taptap.cn/device",
    },
    True: {  # 国际服
        "client_id": "kviehleldgxsagpozb",
        "app_key": "tG9CTm0LDD736k9HMM9lBZrbeBGRmUkjSfNLDNib",
        "accounts": "https://accounts.tapapis.com",
        "open_api": "https://open.tapapis.com",
        "lc": "https://kviehlel.cloud.ap-sg.tapapis.com",
        "device_url": "https://accounts.taptap.com/device",
    },
}

UA = "UnityPlayer/2021.3.0f1 (UnityWebRequest/1.0, libcurl/7.80.0-DEV)"
TAPSDK_VERSION = "2.1"


class TapTapError(Exception):
    """TapTap 登录流程里的可读错误（直接展示给用户）。"""


# ---------------------------------------------------------------------------
# HTTP / 签名
# ---------------------------------------------------------------------------

def _http_json(method: str, url: str, form: dict | None = None,
               headers: dict | None = None, raw: bytes | None = None,
               timeout: int = 20) -> tuple[int, dict]:
    """发请求并尽量解析成 JSON；网络错误统一转成 TapTapError。"""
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
            text = resp.read().decode("utf-8", "replace")
            status = resp.status
    except urllib.error.HTTPError as exc:
        status = exc.code
        text = exc.read().decode("utf-8", "replace")
    except urllib.error.URLError as exc:
        raise TapTapError(f"网络错误：{exc.reason}") from exc
    except OSError as exc:
        raise TapTapError(f"网络错误：{exc}") from exc

    try:
        data = json.loads(text)
    except Exception:
        data = {"_raw": text[:400]}
    if not isinstance(data, dict):
        data = {"_raw": data}
    return status, data


def md5_hex(s: str) -> str:
    return hashlib.md5(s.encode("utf-8")).hexdigest()


def lc_sign(app_key: str) -> str:
    ts = int(time.time() * 1000)
    return f"{md5_hex(f'{ts}{app_key}')},{ts}"


def mac_authorization(kid: str, mac_key: str, algorithm: str,
                      method: str, url: str, port: str = "443") -> str:
    rest = url.split("//", 1)[1]
    host, _, path = rest.partition("/")
    uri = "/" + path  # 含 query
    ts = int(time.time())
    nonce = str(random.randint(0, 2147483647))
    normalized = f"{ts}\n{nonce}\n{method}\n{uri}\n{host}\n{port}\n\n"

    algo = hashlib.sha256 if algorithm == "hmac-sha-256" else hashlib.sha1
    digest = hmac.new(mac_key.encode("utf-8"), normalized.encode("utf-8"), algo).digest()
    mac = base64.b64encode(digest).decode("ascii")
    return f'id="{kid}",ts="{ts}",nonce="{nonce}",mac="{mac}"'


def _cfg(intl: bool) -> dict:
    return PROFILES[bool(intl)]


def _info(device_id: str) -> str:
    """info 参数必须是 JSON 字符串，不能是 Python 字典的 repr。"""
    return json.dumps({"device_id": device_id}, separators=(",", ":"))


def _error_detail(res: dict, fallback: str = "") -> str:
    for key in ("error_description", "msg", "message", "error", "_raw"):
        val = res.get(key)
        if isinstance(val, str) and val.strip():
            return val.strip()
    return fallback


def _normalize_token(res: dict) -> dict:
    """把 TapTap 的凭证响应整理成一个扁平字典。

    TapTap 各接口返回结构不统一：有时凭证在 ``data`` 里，有时直接平铺在顶层。
    这里把两层合并，保留顶层的非 data 字段，再覆盖上 data 里的字段。
    """
    body = res.get("data") if isinstance(res.get("data"), dict) else {}
    token = {k: v for k, v in res.items() if k != "data"}
    token.update(body)
    return token


# ---------------------------------------------------------------------------
# 设备码流程
# ---------------------------------------------------------------------------

def request_device_code(intl: bool = False, device_id: str | None = None) -> dict:
    """申请设备码，返回授权码、链接与轮询间隔。"""
    cfg = _cfg(intl)
    device_id = device_id or uuid.uuid4().hex
    st, res = _http_json(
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
    data = res.get("data") if isinstance(res.get("data"), dict) else res
    if st != 200 or not data.get("device_code") or not data.get("user_code"):
        detail = _error_detail(data) or _error_detail(res) or f"HTTP {st}"
        raise TapTapError(f"申请授权码失败：{detail}")

    user_code = str(data["user_code"])
    verify_url = str(data.get("verification_url") or cfg["device_url"])
    qr_url = str(data.get("qrcode_url") or f"{verify_url}?qrcode=1&user_code={user_code}")
    try:
        interval = max(int(data.get("interval") or 2), 2)
    except (TypeError, ValueError):
        interval = 2
    try:
        expires_in = max(int(data.get("expires_in") or 300), 30)
    except (TypeError, ValueError):
        expires_in = 300
    return {
        "intl": bool(intl),
        "device_id": device_id,
        "device_code": str(data["device_code"]),
        "user_code": user_code,
        "verify_url": verify_url,
        "qr_url": qr_url,
        "interval": interval,
        "expires_in": expires_in,
    }


def poll_token(intl: bool, device_id: str, device_code: str) -> dict:
    """查询一次授权结果（不睡眠，不抛网络异常，交给调用方决定节奏）。

    返回 ``{"state": ..., "message": ..., "token": ...}``：
      - ``pending``：用户还没完成授权
      - ``waiting``：授权页面已打开，等待确认
      - ``slow_down``：轮询太快，调用方应加大间隔
      - ``ok``：拿到 TapTap 凭证（``token`` 为扁平字典）
      - ``expired`` / ``denied`` / ``error``：流程终止
    """
    cfg = _cfg(intl)
    try:
        st, res = _http_json(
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
    except TapTapError as exc:
        # 网络抖动不该让整个登录流程崩掉，按「还在等」处理
        return {"state": "pending", "message": str(exc), "token": None}

    body = res.get("data") if isinstance(res.get("data"), dict) else {}
    token = _normalize_token(res)

    # 授权成功的判定：只要拿到 MAC 凭证就算成功（错误响应里不会有 kid/mac_key）
    if token.get("kid") or token.get("mac_key") or token.get("sessionToken"):
        return {"state": "ok", "message": "", "token": token}
    if st in (200, 201) and body and not body.get("error") and res.get("success"):
        return {"state": "ok", "message": "", "token": token}

    code = str(body.get("error") or res.get("error") or "")
    desc = str(body.get("error_description") or res.get("error_description") or "")

    if code in ("authorization_pending", "authorization_waiting", "slow_down"):
        state = {
            "authorization_pending": "pending",
            "authorization_waiting": "waiting",
            "slow_down": "slow_down",
        }[code]
        return {"state": state, "message": desc, "token": None}
    if code in ("expired_token", "invalid_grant"):
        return {"state": "expired", "message": "授权码已过期，请重新获取", "token": None}
    if code == "access_denied":
        return {"state": "denied", "message": "你取消了授权", "token": None}
    if code:
        msg = f"授权失败：{code}" + (f"（{desc}）" if desc else "")
        return {"state": "error", "message": msg, "token": None}
    if st >= 500:
        return {"state": "pending", "message": f"TapTap 服务暂时不可用（HTTP {st}），重试中", "token": None}
    return {"state": "error", "message": f"授权失败（HTTP {st}）：{_error_detail(res, '未知响应')[:200]}", "token": None}


# ---------------------------------------------------------------------------
# 换 sessionToken
# ---------------------------------------------------------------------------

def get_profile(intl: bool, token: dict) -> dict:
    """用 MAC 签名取 TapTap 账号资料。"""
    cfg = _cfg(intl)
    kid = str(token.get("kid") or "")
    mac_key = str(token.get("mac_key") or "")
    if not kid or not mac_key:
        raise TapTapError("授权凭证不完整（缺少 kid / mac_key）")
    scope = str(token.get("scope") or "")
    kind = "profile" if "public_profile" in scope else "basic-info"
    url = f"{cfg['open_api']}/account/{kind}/v1?client_id={cfg['client_id']}"
    auth = mac_authorization(
        kid=kid,
        mac_key=mac_key,
        algorithm=str(token.get("mac_algorithm") or "hmac-sha-1"),
        method="GET",
        url=url,
    )
    try:
        st, res = _http_json("GET", url, headers={"Authorization": "MAC " + auth})
    except TapTapError as exc:
        raise TapTapError(f"获取 TapTap 资料失败：{exc}") from exc
    data = res.get("data") if isinstance(res.get("data"), dict) else {}
    if st != 200 or not data:
        detail = _error_detail(res)
        raise TapTapError(f"获取 TapTap 资料失败（HTTP {st}）" + (f"：{detail}" if detail else ""))
    return data


def exchange_session(intl: bool, profile: dict, token: dict) -> dict:
    """用 TapTap 资料 + 凭证向 LeanCloud 换 sessionToken。"""
    cfg = _cfg(intl)
    auth_data = {**profile, **token}
    payload = json.dumps({"authData": {"taptap": auth_data}}, ensure_ascii=False).encode("utf-8")
    try:
        st, res = _http_json(
            "POST", f"{cfg['lc']}/1.1/users",
            raw=payload,
            headers={
                "X-LC-Id": cfg["client_id"],
                "X-LC-Sign": lc_sign(cfg["app_key"]),
                "Content-Type": "application/json",
            },
        )
    except TapTapError as exc:
        raise TapTapError(f"换取 sessionToken 失败：{exc}") from exc
    if st not in (200, 201) or not res.get("sessionToken"):
        detail = _error_detail(res)
        raise TapTapError(f"换取 sessionToken 失败（HTTP {st}）" + (f"：{detail[:300]}" if detail else ""))
    return res


def complete_login(intl: bool, token: dict) -> dict:
    """TapTap 凭证 → 资料 → LeanCloud sessionToken，返回统一结果。"""
    profile = get_profile(intl, token)
    user = exchange_session(intl, profile, token)
    nickname = str(user.get("nickname") or profile.get("name") or profile.get("nickname") or "")
    return {
        "token": str(user["sessionToken"]),
        "nickname": nickname,
        "intl": bool(intl),
        "profile": profile,
        "user": user,
    }


def login(intl: bool = False, open_browser: bool = True, on_code=None, on_tick=None,
          opener=None, sleep=time.sleep, timeout: float | None = None) -> dict:
    """阻塞式完成整套设备码登录（命令行 / 独立脚本用）。

    ``on_code(info)`` 在拿到授权码时调用；``on_tick(elapsed, total, state, msg)``
    每次轮询后调用，方便打印进度。网页端不用这个函数，而是由服务端按请求轮询。
    """
    intl = bool(intl)
    info = request_device_code(intl)
    if on_code:
        on_code(info)

    if open_browser:
        url = info["qr_url"] or info["verify_url"]
        try:
            if opener is not None:
                opener(url)
            else:
                import webbrowser

                webbrowser.open(url)
        except Exception:
            pass

    total = float(timeout if timeout is not None else info["expires_in"])
    start = time.time()
    deadline = start + total
    interval = info["interval"]
    last_msg = ""

    while True:
        if time.time() >= deadline:
            raise TapTapError("等待授权超时，请重新登录")
        res = poll_token(intl, info["device_id"], info["device_code"])
        state = res["state"]
        if state == "ok":
            return complete_login(intl, res["token"])
        if state == "slow_down":
            interval = min(interval + 2, 8)
        elif state in ("pending", "waiting"):
            last_msg = res.get("message") or last_msg
        else:
            raise TapTapError(res.get("message") or "授权失败")
        if on_tick:
            on_tick(time.time() - start, total, state, last_msg)
        sleep(interval)
