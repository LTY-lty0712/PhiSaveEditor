"""TapTap（LeanCloud）云存档读写。

仅做「读」与「用户主动确认后的写」，写之前会把新文件重新下载回来做 MD5 校验，
校验不通过就不会把 _GameSave 指针切过去，避免把坏档推上云端。
"""

from __future__ import annotations

import base64
import hashlib
import json
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timezone

from . import meta
from ._version import __version__ as APP_VERSION
from .codec import Reader, Writer
from .model import DIFFS, SaveFile

# 客户端版本，随 phisave/_version.py 走，别再单独写字面量

BASE = {
    False: "https://rak3ffdi.cloud.tds1.tapapis.cn/1.1/",
    True: "https://kviehlel.cloud.ap-sg.tapapis.com/1.1/",
}
LC_ID = {False: "rAK3FfdieFob2Nn8Am", True: "kviehleldgxsagpozb"}
LC_KEY = {
    False: "Qr9AEqtuoSVS3zeD6iVbM4ZC0AtkJcQ89tywVyi0",
    True: "tG9CTm0LDD736k9HMM9lBZrbeBGRmUkjSfNLDNib",
}


class CloudError(Exception):
    pass


def _request(method: str, url: str, token: str | None = None, intl: bool = False,
             body: bytes | None = None, ctype: str | None = None,
             auth: str | None = None, timeout: int = 25) -> tuple[int, bytes]:
    headers = {
        "X-LC-Id": LC_ID[intl],
        "X-LC-Key": LC_KEY[intl],
        "User-Agent": "LeanCloud-CSharp-SDK/1.0.3",
        "Accept": "application/json",
    }
    if token:
        headers["X-LC-Session"] = token
    if ctype:
        headers["Content-Type"] = ctype
    if auth:
        headers["Authorization"] = auth
    req = urllib.request.Request(url, data=body, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            return resp.status, resp.read()
    except urllib.error.HTTPError as exc:
        detail = exc.read().decode("utf-8", "replace")[:400]
        raise CloudError(f"云端返回 {exc.code}：{detail or exc.reason}") from exc
    except urllib.error.URLError as exc:
        raise CloudError(f"网络错误：{exc.reason}") from exc


def _api(token: str, intl: bool, path: str) -> str:
    return BASE[intl] + path


def _json(data: bytes):
    try:
        return json.loads(data.decode("utf-8"))
    except Exception as exc:
        raise CloudError("云端返回了非 JSON 数据") from exc


def profile(token: str, intl: bool = False) -> dict:
    _, raw = _request("GET", _api(token, intl, "users/me"), token, intl)
    obj = _json(raw)
    return {
        "nickname": obj.get("nickname"),
        "objectId": obj.get("objectId"),
        "shortId": obj.get("shortId"),
    }


def _save_info(token: str, intl: bool) -> dict:
    me = profile(token, intl)
    uid = me["objectId"]
    where = json.dumps({"user": {"__type": "Pointer", "className": "_User", "objectId": uid}}, separators=(",", ":"))
    q = urllib.parse.urlencode({"skip": 0, "limit": 100, "where": where, "include": "cover,gameFile"})
    _, raw = _request("GET", _api(token, intl, f"classes/_GameSave?{q}"), token, intl)
    results = _json(raw).get("results") or []
    if not results:
        raise CloudError("该账号没有云端存档，请先在游戏内同步一次")
    item = results[0]
    return {
        "objectId": item.get("objectId"),
        "updatedAt": item.get("updatedAt"),
        "summary": item.get("summary"),
        "file": item.get("gameFile") or {},
        "userObjectId": uid,
        "nickname": me.get("nickname"),
        "shortId": me.get("shortId"),
    }


# ---------------------------------------------------------------------------
# summary
# ---------------------------------------------------------------------------

def parse_summary(raw: bytes) -> dict:
    r = Reader(raw)
    return {
        "saveVersion": r.u8(),
        "challenge": r.u16(),
        "rks": round(r.f32(), 4),
        "gameVersion": r.varshort(),
        "avatar": r.string(),
        "EZ": [r.u16(), r.u16(), r.u16()],
        "HD": [r.u16(), r.u16(), r.u16()],
        "IN": [r.u16(), r.u16(), r.u16()],
        "AT": [r.u16(), r.u16(), r.u16()],
    }


def build_summary(summary: dict) -> bytes:
    w = Writer()
    w.u8(int(summary.get("saveVersion", 81)))
    w.u16(int(summary.get("challenge", 0)))
    w.f32(float(summary.get("rks", 0)))
    w.varshort(int(summary.get("gameVersion", 0)))
    w.string(str(summary.get("avatar", "")))
    for diff in ("EZ", "HD", "IN", "AT"):
        vals = list(summary.get(diff) or [0, 0, 0])[:3]
        while len(vals) < 3:
            vals.append(0)
        for v in vals:
            w.u16(int(v))
    return w.getvalue()


def rebuild_summary(old: dict, save: SaveFile) -> dict:
    """按存档内容重算 RKS / 课题分 / 各难度通关统计，保留存档版本与游戏版本。"""
    records = save.records.get("records", [])
    out = dict(old)
    out["rks"] = round(meta.compute_rks(records), 4)
    out["challenge"] = int(save.progress.get("challengeModeRank", 0))
    out["avatar"] = str(save.user.get("avatar") or old.get("avatar") or "")

    counts = {d: [0, 0, 0] for d in ("EZ", "HD", "IN", "AT")}
    best = {}
    for rec in records:
        sid = meta.normalize(rec.get("name", ""))
        for i, diff in enumerate(DIFFS[:4]):
            lv = (rec.get("levels") or {}).get(diff)
            if lv is None:
                continue
            const = meta.constant(sid, diff)
            if const is not None:
                best[sid] = max(best.get(sid, 0), const)
            acc = float(lv.get("acc", 0))
            counts[diff][0] += 1
            if (int(rec.get("fc", 0)) >> i) & 1:
                counts[diff][1] += 1
            if acc >= 100.0:
                counts[diff][2] += 1
    out.update(counts)

    # gameVersion 保持云端原值；saveVersion 也保持，避免版本判断异常
    return out


# ---------------------------------------------------------------------------
# 读档
# ---------------------------------------------------------------------------

def fetch(token: str, intl: bool = False) -> dict:
    info = _save_info(token, intl)
    file = info["file"]
    url = file.get("url")
    if not url:
        raise CloudError("云端存档文件缺失")
    status, data = _request("GET", url, token, intl)
    if status != 200 or len(data) < 32:
        raise CloudError("下载云存档失败")

    checksum = ((file.get("metaData") or {}).get("_checksum") or "").lower()
    actual = hashlib.md5(data).hexdigest()
    if checksum and actual != checksum:
        raise CloudError(f"云存档 MD5 校验失败（云端 {checksum} / 实际 {actual}）")

    raw_summary = b""
    summary = {}
    if info.get("summary"):
        try:
            raw_summary = base64.b64decode(info["summary"])
            summary = parse_summary(raw_summary)
        except Exception:
            summary = {}

    return {
        "data": data,
        "summaryRaw": info.get("summary"),
        "summary": summary,
        "saveObjectId": info["objectId"],
        "fileObjectId": file.get("objectId"),
        "userObjectId": info["userObjectId"],
        "profile": {
            "nickname": info.get("nickname"),
            "shortId": info.get("shortId"),
            "updatedAt": info.get("updatedAt"),
            "checksum": checksum,
            "size": len(data),
            "summary": summary,
        },
    }


# ---------------------------------------------------------------------------
# 写档
# ---------------------------------------------------------------------------

def _file_token(token: str, intl: bool, data: bytes, uid: str) -> dict:
    payload = {
        "name": ".save",
        "__type": "File",
        "ACL": {uid: {"read": True, "write": True}},
        "prefix": "gamesaves",
        "metaData": {
            "_checksum": hashlib.md5(data).hexdigest(),
            "prefix": "gamesaves",
            "size": len(data),
        },
    }
    status, raw = _request("POST", _api(token, intl, "fileTokens"), token, intl,
                           json.dumps(payload).encode(), "application/json")
    return _json(raw)


def _upload_blob(token: str, intl: bool, data: bytes, uid: str) -> dict:
    info = _file_token(token, intl, data, uid)
    bucket = info["bucket"]
    key_b64 = base64.b64encode(info["key"].encode()).decode()
    base = info["upload_url"].rstrip("/")
    obj = (f"{base}/buckets/{urllib.parse.quote(bucket, safe='')}"
           f"/objects/{urllib.parse.quote(key_b64, safe='')}")
    auth = "UpToken " + info["token"]

    _, raw = _request("POST", obj + "/uploads", None, intl, b"", "application/octet-stream", auth)
    upload_id = _json(raw)["uploadId"]

    _, raw = _request("PUT", f"{obj}/uploads/{upload_id}/1", None, intl, data,
                      "application/octet-stream", auth)
    etag = _json(raw).get("etag")

    parts = json.dumps({"parts": [{"partNumber": 1, "etag": etag}]}).encode()
    _request("POST", f"{obj}/uploads/{upload_id}", None, intl, parts, "application/json", auth)

    cb = json.dumps({"result": True, "token": info["key"].encode().hex().upper()}).encode()
    _request("POST", _api(token, intl, "fileCallback"), token, intl, cb, "application/json")
    return info


def upload(token: str, intl: bool, blob: bytes, save: SaveFile, ctx: dict) -> dict:
    uid = ctx.get("userObjectId") or profile(token, intl)["objectId"]
    old_summary = {}
    if ctx.get("summary"):
        try:
            old_summary = parse_summary(base64.b64decode(ctx["summary"]))
        except Exception:
            old_summary = {}

    summary = rebuild_summary(old_summary, save)
    packed = build_summary(summary)

    info = _upload_blob(token, intl, blob, uid)

    # 回读校验：确认云端拿到的字节与本地完全一致
    verified = False
    note = ""
    try:
        status, back = _request("GET", info["url"], token, intl)
        if status == 200 and hashlib.md5(back).hexdigest() == hashlib.md5(blob).hexdigest():
            verified = True
        else:
            note = "回读内容与本地不一致"
    except Exception as exc:
        note = f"无法回读校验（{exc}）"

    if note and not verified:
        raise CloudError(f"上传后校验失败，已中止切换云存档指针：{note}")

    now = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.") + f"{datetime.now(timezone.utc).microsecond // 1000:03d}Z"
    payload = {
        "summary": base64.b64encode(packed).decode(),
        "modifiedAt": {"__type": "Date", "iso": now},
        "gameFile": {"__type": "Pointer", "className": "_File", "objectId": info["objectId"]},
        "ACL": {uid: {"read": True, "write": True}},
        "user": {"__type": "Pointer", "className": "_User", "objectId": uid},
    }
    object_id = ctx.get("saveObjectId")
    if object_id:
        _request("PUT", _api(token, intl, f"classes/_GameSave/{object_id}"), token, intl,
                 json.dumps(payload).encode(), "application/json")
    else:
        _, raw = _request("POST", _api(token, intl, "classes/_GameSave"), token, intl,
                          json.dumps(payload).encode(), "application/json")
        object_id = _json(raw).get("objectId")

    return {
        "ok": True,
        "verified": verified,
        "saveObjectId": object_id,
        "fileObjectId": info["objectId"],
        "checksum": hashlib.md5(blob).hexdigest(),
        "updatedAt": now,
        "summary": summary,
    }
