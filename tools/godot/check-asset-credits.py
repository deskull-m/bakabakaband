#!/usr/bin/env python3
"""godot_project/assets/ の素材ファイルが、すべて godot_project/assets/CREDITS.md に載っているかを確かめる (#10051)。

CREDITS.md の表に `<assets からの相対パス>` の形で書かれていないファイルがあれば一覧を出して失敗する。
Godot のインポートの付属ファイル (.import) と CREDITS.md 自身は対象外。

使い方: python3 tools/godot/check-asset-credits.py
"""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
ASSETS = ROOT / "godot_project" / "assets"
CREDITS = ASSETS / "CREDITS.md"
IGNORED_SUFFIXES = {".import", ".md"}


def listed_paths(text: str) -> set[str]:
    """表の行の先頭の列に `...` で書かれたパス"""
    paths = set()
    for line in text.splitlines():
        match = re.match(r"^\|\s*`([^`]+)`", line)
        if match:
            paths.add(match.group(1))
    return paths


def main() -> int:
    if not CREDITS.exists():
        print(f"{CREDITS.relative_to(ROOT)} が無い")
        return 1
    listed = listed_paths(CREDITS.read_text(encoding="utf-8"))
    files = sorted(
        p.relative_to(ASSETS).as_posix()
        for p in ASSETS.rglob("*")
        if p.is_file() and p.suffix not in IGNORED_SUFFIXES
    )
    missing = [f for f in files if f not in listed]
    stale = sorted(p for p in listed if not (ASSETS / p).is_file())
    for f in missing:
        print(f"CREDITS.md に載っていない: {f}")
    for p in stale:
        print(f"CREDITS.md に載っているが無い: {p}")
    if missing or stale:
        return 1
    print(f"{len(files)} 個の素材ファイルがすべて CREDITS.md に載っている")
    return 0


if __name__ == "__main__":
    sys.exit(main())
