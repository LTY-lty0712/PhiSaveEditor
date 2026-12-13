"""Phigros 云存档（game_record.dat / save.dat）的完整解析与重建。

存档本身是一个 ZIP，里面每个条目都是 ``[1 字节版本号] + AES-256-CBC(明文)``：

============  ==========================================  ==============
条目            内容                                        版本
============  ==========================================  ==============
gameProgress  主线进度、货币、解锁位、第九章剧情状态            1 ~ 6
gameRecord    全曲成绩（分数 / ACC / FC）                    1
gameKey       收藏品与单曲解锁、曲绘、头像等 Key 状态         1 ~ 3
settings      玩家设置（音量、延迟、按键缩放……）              1
user          昵称展示、签名、头像、背景                      1
============  ==========================================  ==============
"""

from __future__ import annotations

import io
import json
import zipfile
from typing import Any

from . import aes
from .codec import Reader, ReadError, Writer, bits_of, pack_bits

DIFFS = ("EZ", "HD", "IN", "AT", "Legacy")
DIFF_DISPLAY = ("EZ", "HD", "IN", "AT", "Legacy")

ENTRY_ORDER = ("gameKey", "gameProgress", "settings", "user", "gameRecord")


# ---------------------------------------------------------------------------
# 结构定义： (字段名, 类型)
#   bool / u8 / u16 / i32 / f32 / str / var
#   bits   —— 1 字节位掩码（bits 参数表示有效位数，仅用于界面）
#   nib_lo / nib_hi —— 同一个字节的低 / 高 4 位
# ---------------------------------------------------------------------------

PROGRESS_BASE = [
    ("isFirstRun", "bool"),
    ("legacyChapterFinished", "bool"),
    ("alreadyShowCollectionTip", "bool"),
    ("alreadyShowAutoUnlockINTip", "bool"),
    ("completed", "str"),
    ("songUpdateInfo", "u8"),
    ("challengeModeRank", "u16"),
    ("money", "money"),
    ("unlockFlagOfSpasmodic", "bits4"),
    ("unlockFlagOfIgallta", "bits4"),
    ("unlockFlagOfRrharil", "bits4"),
    ("flagOfSongRecordKey", "bits8"),
]

PROGRESS_V2 = [("randomVersionUnlocked", "bits6")]
PROGRESS_V3 = [
    ("chapter8UnlockBegin", "bool"),
    ("chapter8UnlockSecondPhase", "bool"),
    ("chapter8Passed", "bool"),
    ("chapter8SongUnlocked", "bits6"),
]
PROGRESS_V4 = [("flagOfSongRecordKeyTakumi", "bits3")]
PROGRESS_V5 = [
    ("chapter9UnlockBegin", "bool"),
    ("chapter9SecretChallengePendingLifeUnlock", "bool"),
    ("chapter9SongUnlocked", "bits6"),
    ("chapter9SecretChallengeLifeTier", "nib_lo"),
    ("chapter9SecretChallengeSelectedLifeTier", "nib_hi"),
    ("chapter9SecretPassword", "str"),
]
PROGRESS_V6 = [
    ("chapter9Phase2SongUnlocked", "bits6"),
    ("chapter9Phase2Begin", "bool"),
    ("chapter9Phase2Passed", "bool"),
    ("c9BaselineChallengeReached", "bool"),
    ("chapter9Phase2Step", "u8"),
]

PROGRESS_SCHEMAS = {
    1: PROGRESS_BASE,
    2: PROGRESS_BASE + PROGRESS_V2,
    3: PROGRESS_BASE + PROGRESS_V2 + PROGRESS_V3,
    4: PROGRESS_BASE + PROGRESS_V2 + PROGRESS_V3 + PROGRESS_V4,
    5: PROGRESS_BASE + PROGRESS_V2 + PROGRESS_V3 + PROGRESS_V4 + PROGRESS_V5,
    6: PROGRESS_BASE + PROGRESS_V2 + PROGRESS_V3 + PROGRESS_V4 + PROGRESS_V5 + PROGRESS_V6,
}

KEY_SCHEMA = {
    1: [("keyList", "keylist"), ("lanotaReadKeys", "bits6")],
    2: [("keyList", "keylist"), ("lanotaReadKeys", "bits6"), ("camelliaReadKey", "u8")],
    3: [
        ("keyList", "keylist"),
        ("lanotaReadKeys", "bits6"),
        ("camelliaReadKey", "u8"),
        ("sideStory4BeginReadKey", "u8"),
        ("oldScoreClearedV390", "u8"),
    ],
}

RECORD_SCHEMA = {1: [("records", "reclist")]}

SETTINGS_SCHEMA = {
    1: [
        ("chordSupport", "bool"),
        ("fcAPIndicator", "bool"),
        ("enableHitSound", "bool"),
        ("lowResolutionMode", "bool"),
        ("deviceName", "str"),
        ("bright", "f32"),
        ("musicVolume", "f32"),
        ("effectVolume", "f32"),
        ("hitSoundVolume", "f32"),
        ("soundOffset", "f32"),
        ("noteScale", "f32"),
    ]
}

USER_SCHEMA = {
    1: [
        ("showPlayerId", "bool"),
        ("selfIntro", "str"),
        ("avatar", "str"),
        ("background", "str"),
    ]
}

SCHEMAS = {
    "gameProgress": PROGRESS_SCHEMAS,
    "gameKey": KEY_SCHEMA,
    "gameRecord": RECORD_SCHEMA,
    "settings": SETTINGS_SCHEMA,
    "user": USER_SCHEMA,
}

MAX_VERSION = {k: max(v) for k, v in SCHEMAS.items()}


class SaveFormatError(Exception):
    pass


# ---------------------------------------------------------------------------
# 单条目读写
# ---------------------------------------------------------------------------

def _read_value(r: Reader, kind: str) -> Any:
    if kind == "bool":
        return r.boolean()
    if kind == "u8":
        return r.u8()
    if kind == "u16":
        return r.u16()
    if kind == "i32":
        return r.i32()
    if kind == "f32":
        return r.f32()
    if kind == "str":
        return r.string()
    if kind == "var":
        return r.varshort()
    if kind == "money":
        return [r.varshort() for _ in range(5)]
    if kind.startswith("bits"):
        return r.u8()
    if kind == "nib_lo":
        return r.u8() & 0x0F
    if kind == "nib_hi":
        return (r.data[r.pos - 1] >> 4) & 0x0F
    if kind == "keylist":
        count = r.varshort()
        out = []
        for _ in range(count):
            name = r.string()
            length = r.u8()
            start = r.pos
            type_mask = r.u8()
            flags = [r.u8() for _ in range(max(0, length - 1))]
            got = r.pos - start
            if got != length and length > got:
                r.take(length - got)
            out.append({"name": name, "type": bits_of(type_mask, 5), "flags": flags})
        return out
    if kind == "reclist":
        count = r.varshort()
        out = []
        for _ in range(count):
            name = r.string()
            size = r.u8()
            start = r.pos
            sub = Reader(r.data, r.pos)
            unlock = sub.u8()
            fc = sub.u8()
            levels = {}
            for i, diff in enumerate(DIFFS):
                if unlock >> i & 1:
                    levels[diff] = {"score": sub.i32(), "acc": round(sub.f32(), 6)}
            used = sub.pos - start
            extra = b""
            if size > used:
                extra = sub.take(size - used)
            elif size < used:
                raise ReadError(f"成绩条目长度异常: {name} 声明 {size} 实际 {used}")
            r.pos = sub.pos
            out.append({
                "name": name,
                "unlock": unlock,
                "fc": fc,
                "levels": levels,
                "_extra": extra.hex(),
            })
        return out
    raise ValueError(f"未知类型 {kind}")


def _write_value(w: Writer, kind: str, value: Any):
    if kind == "bool":
        w.boolean(bool(value))
    elif kind == "u8":
        w.u8(int(value))
    elif kind == "u16":
        w.u16(int(value))
    elif kind == "i32":
        w.i32(int(value))
    elif kind == "f32":
        w.f32(float(value))
    elif kind == "str":
        w.string("" if value is None else str(value))
    elif kind == "var":
        w.varshort(int(value))
    elif kind == "money":
        for v in value:
            w.varshort(int(v))
    elif kind.startswith("bits"):
        w.u8(pack_bits(value if isinstance(value, list) else bits_of(int(value), 8)))
    elif kind == "nib_lo":
        pass  # 与 nib_hi 合并写出，见 _write_entry
    elif kind == "nib_hi":
        pass
    elif kind == "keylist":
        w.varshort(len(value))
        for item in value:
            w.string(item["name"])
            flags = list(item.get("flags") or [])
            w.u8(1 + len(flags))
            w.u8(pack_bits(item["type"], 5))
            for f in flags:
                w.u8(int(f))
    elif kind == "reclist":
        w.varshort(len(value))
        for item in value:
            w.string(item["name"])
            payload = Writer()
            unlock = int(item.get("unlock", 0)) & 0x1F
            fc = int(item.get("fc", 0)) & 0x1F
            levels = item.get("levels") or {}
            for i, diff in enumerate(DIFFS):
                if diff in levels:
                    unlock |= 1 << i
                else:
                    unlock &= ~(1 << i)
            # 未声明的难度若原本存在也保留
            payload.u8(unlock)
            payload.u8(fc)
            for i, diff in enumerate(DIFFS):
                if unlock >> i & 1:
                    lv = levels.get(diff)
                    if lv is None:
                        lv = {"score": 0, "acc": 0.0}
                    payload.i32(int(lv.get("score", 0)))
                    payload.f32(float(lv.get("acc", 0.0)))
            body = payload.getvalue()
            extra = bytes.fromhex(item.get("_extra") or "")
            w.u8(len(body) + len(extra))
            w.raw(body)
            if extra:
                w.raw(extra)
    else:
        raise ValueError(f"未知类型 {kind}")


def _write_entry(w: Writer, schema, data: dict):
    i = 0
    while i < len(schema):
        name, kind = schema[i]
        if kind == "nib_lo":
            lo = int(data.get(name, 0)) & 0x0F
            hi_name, hi_kind = schema[i + 1]
            hi = int(data.get(hi_name, 0)) & 0x0F
            w.u8(lo | (hi << 4))
            i += 2
            continue
        _write_value(w, kind, data.get(name))
        i += 1


def parse_entry(name: str, blob: bytes) -> dict:
    if len(blob) < 2:
        raise SaveFormatError(f"{name} 长度异常")
    version = blob[0]
    plain = aes.decrypt(blob[1:])
    schemas = SCHEMAS[name]
    known = MAX_VERSION[name]
    use = min(version, known)
    if use not in schemas and version not in schemas:
        # 极旧版本，用最低版本兜底
        use = min(schemas)
    schema = schemas.get(version) or schemas[use]

    r = Reader(plain)
    result: dict[str, Any] = {"_version": version}
    if version > known:
        result["_unsupported_version"] = True
    i = 0
    while i < len(schema):
        field, kind = schema[i]
        if kind == "nib_lo":
            byte = r.u8()
            result[field] = byte & 0x0F
            hi_name, hi_kind = schema[i + 1]
            if hi_kind == "nib_hi":
                result[hi_name] = (byte >> 4) & 0x0F
                i += 2
                continue
        result[field] = _read_value(r, kind)
        i += 1
    if r.remaining() > 0:
        result["_extra"] = r.take(r.remaining()).hex()
    return result


def build_entry(name: str, data: dict) -> bytes:
    version = int(data.get("_version", MAX_VERSION[name]))
    schemas = SCHEMAS[name]
    if version in schemas:
        schema = schemas[version]
    else:
        schema = schemas[MAX_VERSION[name]]
        if version < min(schemas):
            version = min(schemas)
    w = Writer()
    _write_entry(w, schema, data)
    extra = bytes.fromhex(data.get("_extra") or "")
    if extra:
        w.raw(extra)
    return bytes([version]) + aes.encrypt(w.getvalue())


# ---------------------------------------------------------------------------
# 整个存档
# ---------------------------------------------------------------------------

class SaveFile:
    """一个 game_record.dat"""

    def __init__(self):
        self.entries: dict[str, dict] = {}
        self.extra_files: list[tuple[str, bytes]] = []
        self.raw_entries: dict[str, bytes] = {}
        self.source_name = ""
        self.original: bytes | None = None

    # -- 载入 / 导出 -----------------------------------------------------
    @classmethod
    def from_bytes(cls, data: bytes, name: str = "") -> "SaveFile":
        self = cls()
        self.original = data
        self.source_name = name
        try:
            zf = zipfile.ZipFile(io.BytesIO(data))
        except zipfile.BadZipFile as exc:
            raise SaveFormatError(
                "不是有效的 ZIP 存档。请确认文件是 game_record.dat（云存档），而不是本地缓存。"
            ) from exc
        with zf:
            for info in zf.infolist():
                if info.is_dir():
                    continue
                raw = zf.read(info.filename)
                base = info.filename.rsplit("/", 1)[-1]
                if base in SCHEMAS:
                    try:
                        self.entries[base] = parse_entry(base, raw)
                    except Exception as exc:  # 无法解析时原样保留
                        self.raw_entries[base] = raw
                        self.entries[base] = {"_version": raw[0] if raw else 0, "_raw": raw.hex(), "_error": str(exc)}
                else:
                    self.extra_files.append((info.filename, raw))
        missing = [k for k in ENTRY_ORDER if k not in self.entries]
        if missing:
            raise SaveFormatError("存档缺少条目：" + ", ".join(missing))
        return self

    @classmethod
    def from_file(cls, path: str) -> "SaveFile":
        with open(path, "rb") as f:
            return cls.from_bytes(f.read(), path)

    def to_bytes(self) -> bytes:
        # 必须是 stored（method=0），不能用 deflate。
        # 游戏自己上传的存档是 csize == usize 的 stored 形式；改成 deflate 后
        # Phigros 的解析器会卡死在同步界面，云存档列表也不显示。
        # 详见 c/README.md「字节级兼容性」。
        buf = io.BytesIO()
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as zf:
            for name in ENTRY_ORDER:
                data = self.entries[name]
                if "_raw" in data:
                    blob = bytes.fromhex(data["_raw"])
                else:
                    blob = build_entry(name, data)
                zf.writestr(zipfile.ZipInfo(name, (2024, 1, 1, 0, 0, 0)), blob, zipfile.ZIP_STORED)
            for name, raw in self.extra_files:
                zf.writestr(zipfile.ZipInfo(name, (2024, 1, 1, 0, 0, 0)), raw, zipfile.ZIP_STORED)
        return buf.getvalue()

    def to_file(self, path: str):
        with open(path, "wb") as f:
            f.write(self.to_bytes())

    # -- JSON -----------------------------------------------------------
    def to_json(self) -> dict:
        return {
            "format": "phigros-save",
            "entries": {k: self.entries[k] for k in ENTRY_ORDER},
        }

    def apply_json(self, obj: dict):
        src = obj.get("entries", obj)
        for name in ENTRY_ORDER:
            if name in src:
                if "_raw" in src[name]:
                    continue
                self.entries[name] = src[name]
        return self

    # -- 便捷访问 -------------------------------------------------------
    @property
    def progress(self) -> dict:
        return self.entries["gameProgress"]

    @property
    def records(self) -> dict:
        return self.entries["gameRecord"]

    @property
    def keys(self) -> dict:
        return self.entries["gameKey"]

    @property
    def settings(self) -> dict:
        return self.entries["settings"]

    @property
    def user(self) -> dict:
        return self.entries["user"]

    def summary_text(self) -> str:
        p = self.progress
        lines = [
            f"gameProgress 版本 {p.get('_version')}",
            f"gameKey      版本 {self.keys.get('_version')}",
            f"gameRecord   版本 {self.records.get('_version')}",
            f"曲目记录     {len(self.records.get('records', []))} 首",
            f"课题分       {p.get('challengeModeRank')}",
            f"货币         {p.get('money')}",
        ]
        return "\n".join(lines)

    def format_warnings(self) -> list[str]:
        """解析层面的告警：未知版本、无法解析的条目、被保留的未知字节。"""
        out: list[str] = []
        for name in ENTRY_ORDER:
            data = self.entries.get(name, {})
            if "_raw" in data:
                out.append(f"{name} 无法解析，已原样保留（不会修改该条目）")
            elif data.get("_unsupported_version"):
                out.append(f"{name} 版本 {data.get('_version')} 高于本工具已知版本，尾部数据将原样保留")
            if data.get("_extra"):
                out.append(f"{name} 含有未知字段（{len(data['_extra']) // 2} 字节），已保留")
        return out

    def warnings(self) -> list[str]:
        """格式告警 + 语义一致性检查。"""
        out = self.format_warnings()
        p = self.progress
        if not isinstance(p.get("chapter8UnlockBegin", True), bool):
            return out

        if p.get("chapter8UnlockSecondPhase") and not p.get("chapter8UnlockBegin"):
            out.append("第八章：已进入第二阶段，但入场未解锁")
        if p.get("chapter8Passed") and not p.get("chapter8UnlockSecondPhase"):
            out.append("第八章：已通关，但第二阶段未解锁")

        ch9_keys = [
            "chapter9UnlockBegin", "chapter9SecretChallengePendingLifeUnlock",
            "chapter9Phase2Begin", "chapter9Phase2Passed", "c9BaselineChallengeReached",
        ]
        ch9_active = any(p.get(k) for k in ch9_keys) or bool(p.get("chapter9SongUnlocked")) \
            or bool(p.get("chapter9Phase2SongUnlocked")) or p.get("chapter9Phase2Step") \
            or (p.get("chapter9SecretChallengeLifeTier") or 0) > 0
        if ch9_active and not p.get("chapter8Passed", True):
            out.append("第九章：存在进度，但第八章尚未通关（游戏内可能不识别）")
        if not p.get("chapter9UnlockBegin", True):
            if p.get("chapter9SongUnlocked") or p.get("chapter9Phase2SongUnlocked"):
                out.append("第九章：未入场却已有歌曲解锁")
            if p.get("chapter9Phase2Begin") or p.get("chapter9Phase2Step"):
                out.append("第九章里层：未入场却已有进度")
        if (p.get("chapter9SecretChallengeLifeTier") or 0) > 4:
            out.append("第九章：生命档位超出 0~4 范围")
        if (p.get("chapter9SecretChallengeSelectedLifeTier") or 0) > (p.get("chapter9SecretChallengeLifeTier") or 0):
            out.append("第九章：当前选用的生命档位高于已解锁档位")
        if (p.get("chapter9Phase2Step") or 0) > 4:
            out.append("第九章里层：剧情阶段超出 0~4 范围")

        bad = 0
        for rec in self.records.get("records", []):
            for diff, lv in (rec.get("levels") or {}).items():
                score = int(lv.get("score", 0))
                acc = float(lv.get("acc", 0))
                if score < 0 or score > 1000000 or acc < 0 or acc > 100.0001:
                    bad += 1
        if bad:
            out.append(f"成绩：有 {bad} 条记录的分值或 ACC 超出合法范围")
        return out
