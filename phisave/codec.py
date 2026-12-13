"""Phigros 存档二进制读写原语。

对应游戏里的 GameProgressSaveModule / GameRecordSaveModule 的二进制格式：

- 整数小端；``varshort`` 为 7 位 + 最高位续位（1~2 字节）
- ``string`` 为 varshort 字节长度 + UTF-8
- 布尔按位打包，从最低位开始，每 8 个一组；遇到非布尔字段时立即结束当前组
"""

from __future__ import annotations

import struct


class ReadError(Exception):
    pass


class Reader:
    def __init__(self, data: bytes, pos: int = 0):
        self.data = data
        self.pos = pos
        self.bit = 0
        self.bitval = 0

    # -- 基础 -------------------------------------------------------------
    def _need(self, n: int):
        if self.pos + n > len(self.data):
            raise ReadError(f"数据越界：需要 {n} 字节，剩余 {len(self.data) - self.pos}")

    def align(self):
        """结束当前位组（该字节在读取首 bit 时已经消耗）。"""
        self.bit = 0

    def u8(self) -> int:
        self.align()
        self._need(1)
        v = self.data[self.pos]
        self.pos += 1
        return v

    def u16(self) -> int:
        self.align()
        self._need(2)
        v = struct.unpack_from("<H", self.data, self.pos)[0]
        self.pos += 2
        return v

    def i32(self) -> int:
        self.align()
        self._need(4)
        v = struct.unpack_from("<i", self.data, self.pos)[0]
        self.pos += 4
        return v

    def f32(self) -> float:
        self.align()
        self._need(4)
        v = struct.unpack_from("<f", self.data, self.pos)[0]
        self.pos += 4
        return v

    def boolean(self) -> bool:
        if self.bit == 0:
            self._need(1)
            self.bitval = self.data[self.pos]
            self.pos += 1
        v = bool((self.bitval >> self.bit) & 1)
        self.bit = (self.bit + 1) & 7
        return v

    def varshort(self) -> int:
        self.align()
        self._need(1)
        b0 = self.data[self.pos]
        if b0 & 0x80:
            self._need(2)
            b1 = self.data[self.pos + 1]
            self.pos += 2
            return (b0 & 0x7F) | (b1 << 7)
        self.pos += 1
        return b0

    def string(self) -> str:
        n = self.varshort()
        self._need(n)
        raw = self.data[self.pos:self.pos + n]
        self.pos += n
        return raw.decode("utf-8", "surrogateescape")

    def take(self, n: int) -> bytes:
        self.align()
        self._need(n)
        raw = self.data[self.pos:self.pos + n]
        self.pos += n
        return raw

    def remaining(self) -> int:
        return len(self.data) - self.pos


class Writer:
    def __init__(self):
        self.buf = bytearray()
        self.bit = 0
        self.bit_index = -1

    def align(self):
        self.bit = 0

    def u8(self, v: int):
        self.align()
        self.buf.append(int(v) & 0xFF)

    def u16(self, v: int):
        self.align()
        self.buf.extend(struct.pack("<H", int(v) & 0xFFFF))

    def i32(self, v: int):
        self.align()
        self.buf.extend(struct.pack("<i", int(v)))

    def f32(self, v: float):
        self.align()
        self.buf.extend(struct.pack("<f", float(v)))

    def boolean(self, v: bool):
        if self.bit == 0:
            self.buf.append(0)
            self.bit_index = len(self.buf) - 1
        if v:
            self.buf[self.bit_index] |= 1 << self.bit
        self.bit = (self.bit + 1) & 7

    def varshort(self, v: int):
        self.align()
        v = int(v)
        if v < 0 or v > 0x7FFF:
            raise ValueError(f"varshort 超出范围: {v}")
        if v < 0x80:
            self.buf.append(v)
        else:
            self.buf.append((v & 0x7F) | 0x80)
            self.buf.append(v >> 7)

    def string(self, s: str):
        raw = s.encode("utf-8", "surrogateescape")
        self.varshort(len(raw))
        self.buf.extend(raw)

    def raw(self, b: bytes):
        self.align()
        self.buf.extend(b)

    def getvalue(self) -> bytes:
        return bytes(self.buf)


def bits_of(value: int, n: int) -> list[int]:
    return [(value >> i) & 1 for i in range(n)]


def pack_bits(bits: list[int], n: int = 8) -> int:
    v = 0
    for i, b in enumerate(bits[:n]):
        if b:
            v |= 1 << i
    return v
