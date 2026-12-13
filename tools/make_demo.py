"""生成一个用于测试的演示存档（全部为伪造数据）。"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from phisave.selftest import make_save  # noqa: E402


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "samples/demo_game_record.dat"
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    save = make_save()
    save.to_file(out)
    print(f"已生成 {out} ({os.path.getsize(out)} 字节)")


if __name__ == "__main__":
    main()
