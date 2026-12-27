"""命令行入口：python -m phisave ..."""

from __future__ import annotations

import argparse
import json
import os
import sys

from . import cloud, meta
from ._version import __version__ as APP_VERSION
from .console import setup_utf8
from .model import DIFFS, SaveFile


def _load(path: str) -> SaveFile:
    if not os.path.exists(path):
        raise SystemExit(f"文件不存在：{path}")
    return SaveFile.from_file(path)


def _save(save: SaveFile, path: str):
    save.to_file(path)
    print(f"已写出 {path}（{os.path.getsize(path)} 字节）")


# ---------------------------------------------------------------------------
# 路径读写
# ---------------------------------------------------------------------------

def _steps(path: str):
    """把 ``records[12].levels.IN.score`` / ``money.4`` 拆成 ("key"|"idx", 值)。

    裸数字段（``money.4``）既可能是列表下标，也可能是字典里恰好叫 "4" 的键，
    具体按所在容器决定，见 ``_step``。
    """
    for part in path.split("."):
        if not part:
            continue
        if "[" in part:
            name, rest = part.split("[", 1)
            if name:
                yield ("key", name)
            for idx in rest.rstrip("]").split("]["):
                yield ("idx", int(idx))
        else:
            yield ("key", part)


def _step(cur, kind: str, val):
    if kind == "idx":
        return cur[val]
    if isinstance(cur, list) and val.lstrip("-").isdigit():
        return cur[int(val)]
    return cur[val]


def _walk(obj, path: str):
    cur = obj
    for kind, val in _steps(path):
        cur = _step(cur, kind, val)
    return cur


def _assign(obj, path: str, value):
    steps = list(_steps(path))
    if not steps:
        raise ValueError("路径为空")
    cur = obj
    for kind, val in steps[:-1]:
        cur = _step(cur, kind, val)

    kind, val = steps[-1]
    if kind == "idx":
        cur[val] = value
    elif isinstance(cur, list) and val.lstrip("-").isdigit():
        cur[int(val)] = value
    else:
        cur[val] = value


def _coerce(old, text: str):
    if isinstance(old, bool):
        return text.lower() in ("1", "true", "yes", "on")
    if isinstance(old, (int, float)):
        return float(text) if isinstance(old, float) else int(text)
    if isinstance(old, list) and old and isinstance(old[0], int) and text.startswith("["):
        return json.loads(text)
    return text


# ---------------------------------------------------------------------------

def cmd_info(args):
    save = _load(args.file)
    p = save.progress
    print(f"文件            {args.file}")
    print(f"gameProgress    v{p.get('_version')}")
    print(f"gameKey         v{save.keys.get('_version')}")
    print(f"gameRecord      v{save.records.get('_version')}")
    print(f"settings / user v{save.settings.get('_version')} / {save.user.get('_version')}")
    print(f"曲目记录        {len(save.records.get('records', []))} 首")
    print(f"RKS             {meta.compute_rks(save.records.get('records', [])):.4f}")
    st = meta.stats(save.records.get('records', []))
    print(f"谱面成绩        {st['charts']} 个（Φ {st['phi']} / FC {st['fc']}）")
    print(f"课题分          {p.get('challengeModeRank')}")
    print(f"货币            {p.get('money')}")
    print("第八章          入场={} 二阶段={} 通关={} 曲目={:06b}".format(
        p.get("chapter8UnlockBegin"), p.get("chapter8UnlockSecondPhase"),
        p.get("chapter8Passed"), p.get("chapter8SongUnlocked") or 0))
    if p.get("_version", 0) >= 5:
        print("第九章表层      入场={} 曲目={:06b} 生命档位={} 密码={!r}".format(
            p.get("chapter9UnlockBegin"), p.get("chapter9SongUnlocked") or 0,
            p.get("chapter9SecretChallengeLifeTier"), p.get("chapter9SecretPassword")))
    if p.get("_version", 0) >= 6:
        print("第九章里层      入场={} 曲目={:06b} 阶段={} 通关={}".format(
            p.get("chapter9Phase2Begin"), p.get("chapter9Phase2SongUnlocked") or 0,
            p.get("chapter9Phase2Step"), p.get("chapter9Phase2Passed")))
    warns = save.warnings()
    if warns:
        print("\n提示：")
        for w in warns:
            print("  - " + w)


def cmd_dump(args):
    save = _load(args.file)
    data = save.to_json()
    text = json.dumps(data, ensure_ascii=False, indent=2)
    if args.out:
        with open(args.out, "w", encoding="utf-8") as f:
            f.write(text)
        print(f"已写出 {args.out}")
    else:
        print(text)


def cmd_apply(args):
    save = _load(args.file)
    with open(args.json, encoding="utf-8") as f:
        data = json.load(f)
    save.apply_json(data)
    out = args.out or args.file
    _save(save, out)


def cmd_set(args):
    save = _load(args.file)
    for pair in args.assignment:
        if "=" not in pair:
            raise SystemExit(f"参数格式应为 路径=值：{pair}")
        path, value = pair.split("=", 1)
        old = _walk(save.to_json()["entries"], path)
        new = _coerce(old, value)
        _assign(save.entries, path, new)
        print(f"{path}: {old!r} -> {new!r}")
    _save(save, args.out or args.file)


UNLOCK_BITS = {
    "read": 0,          # 收藏品碎片已读
    "songs": 1,         # 单曲解锁
    "collections": 2,   # 收藏品
    "illustration": 3,  # 曲绘
    "avatar": 4,        # 头像
}


def cmd_unlock(args):
    save = _load(args.file)
    p = save.progress
    if args.chapter8:
        p["chapter8UnlockBegin"] = True
        p["chapter8UnlockSecondPhase"] = True
        p["chapter8Passed"] = True
        p["chapter8SongUnlocked"] = 0b111111
        print("第八章：已全部解锁")
    if args.chapter9:
        if not p.get("chapter8Passed"):
            raise SystemExit("第九章依赖第八章通关，请先加 --chapter8")
        if p.get("_version", 0) < 5:
            raise SystemExit("当前 gameProgress 版本不支持第九章")
        p["chapter9UnlockBegin"] = True
        p["chapter9SongUnlocked"] = 0b111111
        p["chapter9SecretChallengeLifeTier"] = 4
        if not p.get("chapter9SecretPassword"):
            p["chapter9SecretPassword"] = "0"
        print("第九章表层：已全部解锁（密码请自行在游戏内填写）")
    if args.chapter9p2:
        if p.get("_version", 0) < 6:
            raise SystemExit("当前 gameProgress 版本不支持第九章里层")
        p["chapter9Phase2Begin"] = True
        p["chapter9Phase2SongUnlocked"] = 0b111111
        p["chapter9Phase2Step"] = 4
        p["c9BaselineChallengeReached"] = True
        print("第九章里层：已全部解锁")

    if args.keys:
        wanted = {UNLOCK_BITS[k] for k in args.keys.split(",") if k in UNLOCK_BITS}
        for item in save.keys.get("keyList", []):
            t = list(item["type"])
            for b in wanted:
                t[b] = 1
            flags = list(item.get("flags") or [])
            need = sum(t)
            if len(flags) < need:
                flags += [1] * (need - len(flags))
            item["type"] = t
            item["flags"] = flags[:need]
        print(f"已置位 {len(save.keys.get('keyList', []))} 个 Key：{args.keys}")

    _save(save, args.out or args.file)


def _taptap_login(args) -> str:
    """跑一遍 TapTap 设备码登录，打印授权码与结果，返回 sessionToken。"""
    from . import taptap

    intl = bool(getattr(args, "intl", False))
    no_browser = bool(getattr(args, "no_browser", False))

    def on_code(info):
        print()
        print(f"  服务器：{'国际服' if info['intl'] else '国服'}")
        print("  已生成授权码，请在浏览器里完成登录：")
        print()
        print(f"     授权码：  {info['user_code']}")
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
        # 每 5 秒刷一次进度，避免刷屏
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
    except taptap.TapTapError as exc:
        print()
        raise SystemExit(f"TapTap 登录失败：{exc}")

    print()
    print("  ✓ 授权成功")
    print(f"  账号：{result['nickname'] or '(未知)'}")
    print()
    print("  你的 sessionToken：")
    print()
    print(f"  {result['token']}")
    print()
    print("  这串等于你的账号凭证，别发给任何人。")
    return result["token"]


def _resolve_token(args) -> str:
    """取 sessionToken：显式传了 --token 就用它，否则走 TapTap 登录。"""
    token = (getattr(args, "token", None) or "").strip()
    if token and not getattr(args, "login", False):
        return token
    if not token and not getattr(args, "login", False):
        raise SystemExit("需要 --token（sessionToken），或者加 --login 先登录 TapTap 账号")
    return _taptap_login(args)


def cmd_login(args):
    token = _taptap_login(args)
    if getattr(args, "out", None):
        with open(args.out, "w", encoding="utf-8") as f:
            f.write(token + "\n")
        print(f"  已写入 {args.out}，用完记得删掉")


def cmd_cloud_fetch(args):
    token = _resolve_token(args)
    result = cloud.fetch(token, args.intl)
    out = args.out or "game_record.dat"
    with open(out, "wb") as f:
        f.write(result["data"])
    p = result["profile"]
    print(f"昵称      {p.get('nickname')}")
    print(f"更新时间  {p.get('updatedAt')}")
    print(f"版本      {p.get('summary', {}).get('gameVersion')} / RKS {p.get('summary', {}).get('rks')}")
    print(f"已保存到  {out}")


def cmd_cloud_upload(args):
    token = _resolve_token(args)
    save = _load(args.file)
    info = cloud.profile(token, args.intl)
    result = cloud.fetch(token, args.intl)
    ctx = {
        "userObjectId": info["objectId"],
        "saveObjectId": result["saveObjectId"],
        "summary": result["summaryRaw"],
    }
    print(f"目标账号：{info.get('nickname')}")
    res = cloud.upload(token, args.intl, save.to_bytes(), save, ctx)
    print(f"上传完成，回读校验：{'通过' if res['verified'] else '未执行'}")
    print(f"新存档 objectId：{res['saveObjectId']}")


def cmd_gui(args):
    from .server import serve

    serve(
        args.port,
        not args.no_browser,
        app_window=not getattr(args, "browser", False),
        mobile=getattr(args, "mobile", False),
    )


def cmd_meta_status(args):
    from . import metaupdate

    st = metaupdate.status()
    where = "导入的表" if st["source"] == "cache" else "内置表"
    print(f"当前曲库：{where}（{st['rows']} 首）")
    print(f"文件位置：{st['path']}")
    if st["source"] == "cache":
        if st["url"]:
            print(f"导入来源：{st['url']}")
        if st["installed_at"]:
            import time as _t

            print("导入时间：" + _t.strftime("%Y-%m-%d %H:%M:%S", _t.localtime(st["installed_at"])))
        print("自动获取最新：phisave meta update（不填 --url）")
        print("回退到内置表：phisave meta reset")


def cmd_meta_update(args):
    from . import metaupdate

    url = (getattr(args, "url", None) or "").strip()
    auto = not url
    if auto:
        print("正在从社区源获取最新曲库…")
    try:
        info = metaupdate.install(url or None)
    except metaupdate.MetaError as exc:
        raise SystemExit(f"曲库更新失败：{exc}")
    print(f"已导入 {info['rows']} 首曲目" + ("（自动获取）" if auto else ""))
    if info.get("added"):
        print(f"比之前的曲库多 {info['added']} 首新曲目")
    if info.get("removed"):
        print(f"比之前的曲库少 {info['removed']} 首（来源里已没有）")
    print(f"来源：{info['source']}")
    print(f"缓存：{meta.CACHE_CSV}")
    print("下次启动（或刷新界面）就生效。")


def cmd_meta_reset(args):
    from . import metaupdate

    try:
        removed = metaupdate.reset()
    except metaupdate.MetaError as exc:
        raise SystemExit(f"回退失败：{exc}")
    print("已删除导入的曲库，回到内置表" if removed else "本来就在用内置表，无需回退")
    print(f"当前曲库：{len(meta.songs())} 首")


def main(argv=None):
    setup_utf8()
    parser = argparse.ArgumentParser(prog="phisave", description="Phigros 云存档读写工具")
    parser.add_argument("--version", action="version", version=f"%(prog)s {APP_VERSION}")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p = sub.add_parser("info", help="查看存档概要")
    p.add_argument("file")
    p.set_defaults(func=cmd_info)

    p = sub.add_parser("dump", help="导出为 JSON")
    p.add_argument("file")
    p.add_argument("-o", "--out")
    p.set_defaults(func=cmd_dump)

    p = sub.add_parser("apply", help="用 JSON 覆盖存档")
    p.add_argument("file")
    p.add_argument("json")
    p.add_argument("-o", "--out")
    p.set_defaults(func=cmd_apply)

    p = sub.add_parser("set", help="按路径修改字段，例如 gameProgress.money.3=999")
    p.add_argument("file")
    p.add_argument("assignment", nargs="+")
    p.add_argument("-o", "--out")
    p.set_defaults(func=cmd_set)

    p = sub.add_parser("unlock", help="批量解锁")
    p.add_argument("file")
    p.add_argument("--chapter8", action="store_true")
    p.add_argument("--chapter9", action="store_true")
    p.add_argument("--chapter9p2", action="store_true")
    p.add_argument("--keys", help="逗号分隔：read,songs,collections,illustration,avatar")
    p.add_argument("-o", "--out")
    p.set_defaults(func=cmd_unlock)

    p = sub.add_parser("login", help="登录 TapTap 账号获取 sessionToken（浏览器授权）")
    p.add_argument("--intl", action="store_true", help="国际服账号")
    p.add_argument("--no-browser", action="store_true", help="不自动打开浏览器")
    p.add_argument("-o", "--out", help="把 sessionToken 写入文件（可选，用完记得删）")
    p.set_defaults(func=cmd_login)

    p = sub.add_parser("fetch", help="从云端下载存档")
    p.add_argument("--token", help="sessionToken（r: 开头）")
    p.add_argument("--login", action="store_true", help="先登录 TapTap 账号自动获取 sessionToken")
    p.add_argument("--no-browser", action="store_true", help="配合 --login：不自动打开浏览器")
    p.add_argument("--intl", action="store_true")
    p.add_argument("-o", "--out")
    p.set_defaults(func=cmd_cloud_fetch)

    p = sub.add_parser("upload", help="上传存档到云端（谨慎）")
    p.add_argument("file")
    p.add_argument("--token", help="sessionToken（r: 开头）")
    p.add_argument("--login", action="store_true", help="先登录 TapTap 账号自动获取 sessionToken")
    p.add_argument("--no-browser", action="store_true", help="配合 --login：不自动打开浏览器")
    p.add_argument("--intl", action="store_true")
    p.set_defaults(func=cmd_cloud_upload)

    p = sub.add_parser("gui", help="启动图形界面")
    p.add_argument("--port", type=int, default=0)
    p.add_argument("--no-browser", action="store_true", help="只起服务，不打开窗口")
    p.add_argument(
        "--browser",
        action="store_true",
        help="用系统默认浏览器打开（默认用 Edge / Chrome 的独立窗口）",
    )
    p.add_argument(
        "--mobile",
        action="store_true",
        help="按移动端界面预览（隐藏本地文件入口，引导用云存档）",
    )
    p.set_defaults(func=cmd_gui)

    p = sub.add_parser("meta", help="曲库（定数表）：查看 / 更新 / 回退")
    msub = p.add_subparsers(dest="meta_cmd", required=True)

    m = msub.add_parser("status", help="看当前用的是内置表还是导入的表")
    m.set_defaults(func=cmd_meta_status)

    m = msub.add_parser("update", help="导入一份 songs.csv；不填 --url 则自动获取最新")
    m.add_argument("--url", help="http(s):// 地址或本地 csv / phi-plugin info.csv 路径；不填则自动从社区源获取最新")
    m.set_defaults(func=cmd_meta_update)

    m = msub.add_parser("reset", help="删掉导入的表，退回内置曲库")
    m.set_defaults(func=cmd_meta_reset)

    args = parser.parse_args(argv)
    try:
        args.func(args)
    except cloud.CloudError as exc:
        raise SystemExit(f"云端错误：{exc}")
    except (KeyError, IndexError, ValueError) as exc:
        raise SystemExit(f"出错：{exc}")


if __name__ == "__main__":
    main()
