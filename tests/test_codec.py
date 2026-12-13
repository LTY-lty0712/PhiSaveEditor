"""二进制原语：varshort、位打包布尔、字符串、越界保护。"""

import pytest

from phisave.codec import ReadError, Reader, Writer, bits_of, pack_bits


# ---------------------------------------------------------------------------
# varshort：7 位 + 最高位续位，1~2 字节
# ---------------------------------------------------------------------------

@pytest.mark.parametrize("value,expected", [
    (0, b"\x00"),
    (1, b"\x01"),
    (127, b"\x7f"),
    (128, b"\x80\x01"),
    (255, b"\xff\x01"),
    (300, b"\xac\x02"),
    (0x7FFF, b"\xff\xff"),
])
def test_varshort_encoding(value, expected):
    w = Writer()
    w.varshort(value)
    assert w.getvalue() == expected
    assert Reader(expected).varshort() == value


def test_varshort_out_of_range():
    for bad in (-1, 0x8000):
        with pytest.raises(ValueError):
            Writer().varshort(bad)


def test_varshort_truncated_raises():
    with pytest.raises(ReadError):
        Reader(b"\x80").varshort()  # 续位说还有一字节，但没有了


# ---------------------------------------------------------------------------
# 位打包布尔
# ---------------------------------------------------------------------------

def test_bool_group_lsb_first():
    w = Writer()
    w.boolean(True)   # bit0
    w.boolean(False)  # bit1
    w.boolean(True)   # bit2
    assert w.getvalue() == b"\x05"


def test_bool_group_flushes_on_byte_boundary():
    """8 个 bool 刚好占满一字节，第 9 个要开新字节。"""
    w = Writer()
    for _ in range(8):
        w.boolean(True)
    w.boolean(True)
    assert w.getvalue() == b"\xff\x01"


def test_bool_then_byte_aligns():
    """bool 组后面接 u8 时，u8 必须另起一字节。"""
    w = Writer()
    w.boolean(True)
    w.u8(0x42)
    assert w.getvalue() == b"\x01\x42"

    r = Reader(b"\x01\x42")
    assert r.boolean() is True
    assert r.u8() == 0x42


def test_bool_roundtrip_all_patterns():
    for pattern in range(256):
        bits = [(pattern >> i) & 1 for i in range(8)]
        w = Writer()
        for b in bits:
            w.boolean(bool(b))
        r = Reader(w.getvalue())
        assert [int(r.boolean()) for _ in range(8)] == bits


# ---------------------------------------------------------------------------
# 字符串
# ---------------------------------------------------------------------------

def test_string_utf8_chinese():
    w = Writer()
    w.string("存档编辑器")
    raw = w.getvalue()
    assert raw[0] == len("存档编辑器".encode())
    assert Reader(raw).string() == "存档编辑器"


def test_string_empty():
    w = Writer()
    w.string("")
    assert w.getvalue() == b"\x00"
    assert Reader(b"\x00").string() == ""


def test_string_long_uses_two_byte_length():
    text = "a" * 200
    w = Writer()
    w.string(text)
    assert w.getvalue()[0] & 0x80
    assert Reader(w.getvalue()).string() == text


def test_string_surrogateescape_roundtrip():
    """非法 UTF-8 字节不能被吞掉，否则写回时数据就变了。"""
    raw = b"\x03\xff\xfe\x41"
    got = Reader(raw).string()
    w = Writer()
    w.string(got)
    assert w.getvalue() == raw


# ---------------------------------------------------------------------------
# 越界与位运算工具
# ---------------------------------------------------------------------------

def test_reader_bounds():
    with pytest.raises(ReadError):
        Reader(b"\x01").u16()
    with pytest.raises(ReadError):
        Reader(b"").u8()
    with pytest.raises(ReadError):
        Reader(b"\x05abc").string()  # 声称 5 字节，只有 3


def test_reader_take_and_remaining():
    r = Reader(b"abcdef")
    assert r.take(2) == b"ab"
    assert r.remaining() == 4
    assert r.take(4) == b"cdef"
    assert r.remaining() == 0


def test_bits_of_and_pack_bits():
    assert bits_of(0b101, 4) == [1, 0, 1, 0]
    assert pack_bits([1, 0, 1, 0]) == 0b0101
    assert pack_bits([1, 1, 1, 1, 1, 1, 1, 1, 1], n=8) == 0xFF


def test_f32_precision():
    w = Writer()
    w.f32(1.23456789)
    assert Reader(w.getvalue()).f32() == pytest.approx(1.23456789, rel=1e-6)
