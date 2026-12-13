"""PhiSave —— Phigros 云存档读写库。"""

from .model import SaveFile, SaveFormatError, DIFFS, ENTRY_ORDER

__all__ = ["SaveFile", "SaveFormatError", "DIFFS", "ENTRY_ORDER"]
__version__ = "1.1.0"
