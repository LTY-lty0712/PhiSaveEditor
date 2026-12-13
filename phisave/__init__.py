"""PhiSave —— Phigros 云存档读写库。"""

from ._version import __version__
from .model import SaveFile, SaveFormatError, DIFFS, ENTRY_ORDER

__all__ = ["SaveFile", "SaveFormatError", "DIFFS", "ENTRY_ORDER", "__version__"]
