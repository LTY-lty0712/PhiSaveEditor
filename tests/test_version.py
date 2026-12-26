"""版本号一致性：phisave/_version.py 是唯一来源。"""

import os
import re

from phisave import cloud
from phisave._version import __version__

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADER = os.path.join(ROOT, "c", "src", "psversion.h")
PYPROJECT = os.path.join(ROOT, "pyproject.toml")


def test_version_format():
    assert re.fullmatch(r"\d+\.\d+\.\d+", __version__), __version__


def test_cloud_uses_same_version():
    assert cloud.APP_VERSION == __version__


def test_c_header_matches():
    with open(HEADER, encoding="utf-8") as f:
        text = f.read()
    m = re.search(r'#define\s+PS_VERSION\s+"([^"]+)"', text)
    assert m, "psversion.h 里找不到 PS_VERSION"
    assert m.group(1) == __version__, "跑 python tools/gen_version.py 重新生成"


def test_c_header_has_wide_string():
    with open(HEADER, encoding="utf-8") as f:
        text = f.read()
    assert f'PS_VERSION_W L"{__version__}"' in text


def test_pyproject_reads_version_dynamically():
    with open(PYPROJECT, encoding="utf-8") as f:
        text = f.read()
    assert 'dynamic = ["version"]' in text
    assert "phisave._version.__version__" in text


def test_briefcase_version_matches():
    """移动端打包配置 [tool.briefcase] 的 version 也要跟 _version.py 一致。"""
    with open(PYPROJECT, encoding="utf-8") as f:
        text = f.read()
    section = re.search(r"^\[tool\.briefcase\]\s*$(.*?)(?=^\[|\Z)", text, re.S | re.M)
    assert section, "pyproject.toml 里缺少 [tool.briefcase]"
    m = re.search(r'^version\s*=\s*"([^"]+)"', section.group(1), re.M)
    assert m, "[tool.briefcase] 里缺少 version"
    assert m.group(1) == __version__, "跑 python tools/gen_version.py 同步"
