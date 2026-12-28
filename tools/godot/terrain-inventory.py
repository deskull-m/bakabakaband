#!/usr/bin/env python3
"""地形とダンジョンの見た目の棚卸し表を作る (#10051 の段階 0)。

lib/edit/TerrainDefinitions.jsonc と lib/edit/DungeonDefinitions.jsonc を読み、
3D 表示で何を描くかの目安になる表を docs/godot-terrain-inventory.md に書き出す。

- 地形: 形状 (ObservedTerrainShape と同じ規則) で見た目の分類に分け、見た目に関わる地形フラグを並べる。
  godot_project/data/visuals.jsonc の全体の定義 (by_tag / by_flag / by_shape) のうち、どれで見た目が決まるかも書く。
- ダンジョン: 床・壁の地形と、雰囲気に関わるフラグを並べる。

使い方:
    python3 tools/godot/terrain-inventory.py           # 表を書き出す
    python3 tools/godot/terrain-inventory.py --check   # 表が最新か確かめる (違えば終了コード 1)
"""

from __future__ import annotations

import argparse
import json
import pathlib
import sys
from collections import Counter

ROOT = pathlib.Path(__file__).resolve().parents[2]
TERRAIN_PATH = ROOT / "lib/edit/TerrainDefinitions.jsonc"
DUNGEON_PATH = ROOT / "lib/edit/DungeonDefinitions.jsonc"
VISUALS_PATH = ROOT / "godot_project/data/visuals.jsonc"
OUTPUT_PATH = ROOT / "docs/godot-terrain-inventory.md"

# src/view/observable-world.cpp の visual_terrain_traits() と同じ一覧 (Godot に届く地形フラグ)
VISUAL_TERRAIN_TRAITS = [
    "LOS", "PROJECTION", "MOVE", "FLOOR", "WALL", "PERMANENT", "GLOW", "GLASS", "STONE", "TUNNEL",
    "MAY_HAVE_GOLD", "HAS_GOLD", "HAS_ITEM", "WATER", "LAVA", "SHALLOW", "DEEP", "POISON_PUDDLE",
    "ACID_PUDDLE", "COLD_PUDDLE", "ELEC_PUDDLE", "DUNG_POOL", "PLASMA", "ICE", "TREE", "PLANT", "THORN",
    "MOUNTAIN", "DOOR", "STAIRS", "SHAFT", "TRAP", "STORE", "BLDG", "ENTRANCE", "TOWN", "QUEST_ENTER",
    "QUEST_EXIT", "PATTERN", "MIRROR", "VOID", "CHAOS_TAINTED", "TENTACLE", "SPIDER_SILK_NET", "PORTAL",
    "RAILWAY", "ANTI_MAGIC", "ANTI_MELEE",
]
# トークンの別名 (src/definitions-reader/terrain-tokens-table.cpp で同じフラグになる綴り)
TERRAIN_FLAG_ALIASES = {
    "LESS": "UP_STAIRS",
    "MORE": "DOWN_STAIRS",
    "HURT_ROCK": "STONE",
    "HURT_DISI": "CAN_DISINTEGRATE",
}
# 表に出すときに省く、ほとんどの地形が持つフラグ
COMMON_TRAITS = {"LOS", "PROJECTION", "MOVE", "TUNNEL"}

# src/view/observable-world.cpp の atmosphere_dungeon_traits() と同じ一覧 (Godot に届くダンジョンのフラグ)
ATMOSPHERE_DUNGEON_TRAITS = [
    "ALWAYS_LIGHT", "DARKNESS", "ARTIFICIAL", "CAVE", "CAVERN", "MAZE", "ARENA", "NO_ROOM", "NO_CAVE",
    "NO_DOORS", "DESTROY", "GLASS_ROOM", "GLASS_DOOR", "CURTAIN", "WATERWAY", "ARTIFICIAL_RIVER",
    "NO_MAGIC", "NO_MELEE",
]
# 川・湖など、出てくる地形に関わるフラグ (表の「川・湖」の列)
WATER_DUNGEON_FLAGS = [
    "WATER_RIVER", "LAVA_RIVER", "ACID_RIVER", "POISONOUS_RIVER", "LAKE_WATER", "LAKE_LAVA",
    "LAKE_RUBBLE", "LAKE_TREE", "LAKE_ACID", "LAKE_POISONOUS",
]

# #10051 で最初に作るダンジョン
PILOT_DUNGEONS = ["ANGBAND", "VOLCANO", "FOREST", "SNOW_FIELD", "GLASS_CASTLE"]

# 形状 → 見た目の分類 (表の並び順)
CATEGORIES = [
    ("WALL", "壁"),
    ("FLOOR", "床"),
    ("LIQUID", "液体"),
    ("TREE", "植物"),
    ("DOOR", "扉"),
    ("STAIRS", "階段"),
    ("ENTRANCE", "店・入口"),
    ("TRAP", "罠"),
    ("OTHER", "その他"),
]


def parse_jsonc(text: str):
    """// と /* */ のコメント、末尾のカンマを許す JSON を読む (文字列の中はそのまま)。"""
    out = []
    i = 0
    in_string = False
    while i < len(text):
        c = text[i]
        if in_string:
            out.append(c)
            if c == "\\" and i + 1 < len(text):
                out.append(text[i + 1])
                i += 2
                continue
            if c == '"':
                in_string = False
            i += 1
            continue
        if c == '"':
            in_string = True
            out.append(c)
            i += 1
        elif text.startswith("//", i):
            while i < len(text) and text[i] != "\n":
                i += 1
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            i = len(text) if end < 0 else end + 2
        else:
            out.append(c)
            i += 1
    stripped = "".join(out)
    result = []
    in_string = False
    i = 0
    while i < len(stripped):
        c = stripped[i]
        if in_string:
            result.append(c)
            if c == "\\" and i + 1 < len(stripped):
                result.append(stripped[i + 1])
                i += 2
                continue
            if c == '"':
                in_string = False
            i += 1
            continue
        if c == '"':
            in_string = True
        elif c == ",":
            j = i + 1
            while j < len(stripped) and stripped[j] in " \t\r\n":
                j += 1
            if j < len(stripped) and stripped[j] in "}]":
                i += 1
                continue
        result.append(c)
        i += 1
    return json.loads("".join(result))


def load(path: pathlib.Path):
    return parse_jsonc(path.read_text(encoding="utf-8"))


def classify_shape(flags: set[str]) -> str:
    """classify_observed_terrain() (src/view/observable-world.cpp) と同じ規則で形状を決める。"""
    if "UP_STAIRS" in flags:
        return "STAIRS_UP"
    if "DOWN_STAIRS" in flags:
        return "STAIRS_DOWN"
    if "TRAP" in flags:
        return "TRAP"
    if "DOOR" in flags:
        return "DOOR_OPEN" if "MOVE" in flags else "DOOR_CLOSED"
    # 店の入口は DOOR も持つので、ゲームと同じく扉 (開いた扉) に分類される
    if flags & {"STORE", "BLDG"}:
        return "ENTRANCE"
    if "WALL" in flags:
        return "WALL"
    if flags & {"WATER", "LAVA", "POISON_PUDDLE"}:
        return "LIQUID"
    if flags & {"TREE", "PLANT"}:
        return "TREE"
    if "FLOOR" in flags:
        return "FLOOR"
    return "OTHER_PASSABLE" if "MOVE" in flags else "OTHER_OBSTACLE"


def category_of(shape: str) -> str:
    if shape.startswith("DOOR"):
        return "DOOR"
    if shape.startswith("STAIRS"):
        return "STAIRS"
    if shape.startswith("OTHER"):
        return "OTHER"
    return shape


def resolve_source(tag: str, traits: list[str], shape: str, terrain_defs: dict) -> str:
    """visual_catalog.gd の resolve_terrain() のうち、場面の無いときの解決の出どころ。"""
    if tag in terrain_defs.get("by_tag", {}):
        return "by_tag"
    for rule in terrain_defs.get("by_flag", []):
        when = rule.get("when", [])
        unless = rule.get("unless", [])
        if when and all(name in traits for name in when) and not any(name in traits for name in unless):
            return "by_flag (" + "+".join(when) + ")"
    if shape in terrain_defs.get("by_shape", {}):
        return "by_shape"
    return "文字"


def escape(text: str) -> str:
    return text.replace("|", "\\|")


def build_terrain_section(terrains: list[dict], visuals: dict) -> list[str]:
    terrain_defs = visuals.get("terrain", {})
    rows = []
    for terrain in terrains:
        flags = {TERRAIN_FLAG_ALIASES.get(flag, flag) for flag in terrain.get("flags", [])}
        traits = [name for name in VISUAL_TERRAIN_TRAITS if name in flags]
        shape = classify_shape(flags)
        rows.append({
            "id": terrain["id"],
            "tag": terrain["key"],
            "name": terrain.get("name", {}).get("ja", "") if isinstance(terrain.get("name"), dict) else str(terrain.get("name", "")),
            "shape": shape,
            "category": category_of(shape),
            "traits": traits,
            "source": resolve_source(terrain["key"], traits, shape, terrain_defs),
            "mimic": terrain.get("mimic", ""),
        })

    lines = ["## 地形", ""]
    lines.append(f"地形は {len(rows)} 種類。形状は `classify_observed_terrain()` と同じ規則で決めている。")
    lines.append("「見た目の出どころ」は `godot_project/data/visuals.jsonc` の全体の定義 (場面の無いとき) のどれで決まるか。")
    lines.append("見た目に関わる地形フラグのうち、ほとんどの地形が持つ " + " / ".join(f"`{name}`" for name in sorted(COMMON_TRAITS)) + " は表から省いた。")
    lines.append("")

    lines.append("### 分類ごとの数")
    lines.append("")
    lines.append("| 分類 | 地形の数 | by_tag | by_flag | by_shape | 文字 |")
    lines.append("|---|---|---|---|---|---|")
    for key, label in CATEGORIES:
        members = [row for row in rows if row["category"] == key]
        counts = Counter(row["source"].split(" ")[0] for row in members)
        lines.append(f"| {label} | {len(members)} | {counts['by_tag']} | {counts['by_flag']} | {counts['by_shape']} | {counts['文字']} |")
    counts = Counter(row["source"].split(" ")[0] for row in rows)
    lines.append(f"| 計 | {len(rows)} | {counts['by_tag']} | {counts['by_flag']} | {counts['by_shape']} | {counts['文字']} |")
    lines.append("")

    lines.append("### 見た目に関わる地形フラグの数")
    lines.append("")
    trait_counts = Counter(name for row in rows for name in row["traits"])
    lines.append("| フラグ | 地形の数 |")
    lines.append("|---|---|")
    for name, count in sorted(trait_counts.items(), key=lambda item: (-item[1], item[0])):
        lines.append(f"| `{name}` | {count} |")
    lines.append("")

    for key, label in CATEGORIES:
        members = [row for row in rows if row["category"] == key]
        lines.append(f"### {label} ({len(members)})")
        lines.append("")
        lines.append("| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |")
        lines.append("|---|---|---|---|---|---|")
        for row in members:
            traits = " ".join(f"`{name}`" for name in row["traits"] if name not in COMMON_TRAITS)
            lines.append(f"| {row['id']} | `{row['tag']}` | {escape(row['name'])} | {row['shape']} | {traits} | {row['source']} |")
        lines.append("")
    return lines


def tile_list(tiles: list[dict]) -> str:
    rates: dict[str, int] = {}
    for tile in tiles:
        rate = int(tile.get("rate", 0))
        if rate > 0:
            rates[tile["terrain"]] = rates.get(tile["terrain"], 0) + rate
    total = sum(rates.values())
    if total <= 0:
        return ""
    # rate は重み (ProbabilityTable が合計で割る) なので、割合に直して出す
    return " / ".join(f"`{name}` {rate * 100 / total:.1f}%" for name, rate in rates.items())


def build_dungeon_section(dungeons: list[dict]) -> list[str]:
    lines = ["## ダンジョン", ""]
    lines.append(f"ダンジョンは {len(dungeons)} 個。★ は #10051 で最初に作るダンジョン。")
    lines.append("「雰囲気のフラグ」は Godot に届くもの (`get_dungeon_catalog()` の traits)。")
    lines.append("タグの無いダンジョンは `visuals.jsonc` の `by_dungeon` で個別の見た目を書けない (全体の定義で描く)。")
    lines.append("")
    lines.append("| ID | タグ | 名前 | 床の地形 | 壁の地形 | 外壁 / 内壁 | 川・湖 | 雰囲気のフラグ |")
    lines.append("|---|---|---|---|---|---|---|---|")
    for dungeon in dungeons:
        flags = dungeon.get("flags", [])
        name = dungeon.get("name", {})
        name = name.get("ja", "") if isinstance(name, dict) else str(name)
        tag = dungeon.get("tag", "")
        mark = "★ " if tag in PILOT_DUNGEONS else ""
        tag_text = f"`{tag}`" if tag else "(タグなし)"
        floor = tile_list(dungeon.get("floor", {}).get("tiles", []))
        wall_def = dungeon.get("wall", {})
        wall = tile_list(wall_def.get("tiles", []))
        outer_inner = f"`{wall_def.get('outer', '')}` / `{wall_def.get('inner', '')}`" if wall_def.get("outer") else ""
        water = " ".join(f"`{flag}`" for flag in WATER_DUNGEON_FLAGS if flag in flags)
        atmosphere = " ".join(f"`{flag}`" for flag in ATMOSPHERE_DUNGEON_TRAITS if flag in flags)
        lines.append(f"| {dungeon['id']} | {mark}{tag_text} | {escape(name)} | {floor} | {wall} | {outer_inner} | {water} | {atmosphere} |")
    lines.append("")
    return lines


def build_document() -> str:
    terrains = load(TERRAIN_PATH)["terrains"]
    dungeons = load(DUNGEON_PATH)["dungeons"]
    visuals = load(VISUALS_PATH)
    lines = [
        "# Godot 3D: 地形とダンジョンの棚卸し",
        "",
        "<!-- tools/godot/terrain-inventory.py が生成する。手で書き換えないこと -->",
        "",
        "[#10051](https://github.com/deskull-m/bakabakaband/issues/10051) の段階 0。3D 表示で地形とダンジョンごとの見た目を作るときの目安にする表。",
        "定義を変えたら `python3 tools/godot/terrain-inventory.py` で作り直す。",
        "",
    ]
    lines += build_dungeon_section(dungeons)
    lines += build_terrain_section(terrains, visuals)
    return "\n".join(lines).rstrip() + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="表が最新か確かめる (違えば終了コード 1)")
    args = parser.parse_args()
    document = build_document()
    if args.check:
        current = OUTPUT_PATH.read_text(encoding="utf-8") if OUTPUT_PATH.exists() else ""
        if current != document:
            print(f"{OUTPUT_PATH.relative_to(ROOT)} が古い。python3 tools/godot/terrain-inventory.py で作り直すこと", file=sys.stderr)
            return 1
        return 0
    OUTPUT_PATH.write_text(document, encoding="utf-8")
    print(f"wrote {OUTPUT_PATH.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
