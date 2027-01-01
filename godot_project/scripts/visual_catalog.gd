extends RefCounted

## 見た目の定義 (data/visuals.jsonc) を読み、地形・クリーチャー・床アイテムの見た目を決める (#9297, #10051)
##
## 解決の順番:
##   地形:  上から順に見て、最初に見つかった定義を使う。「場面」はいまのフロアに合わせて
##          terrain.by_dungeon[ダンジョンのタグ] (ダンジョンの階) か terrain.by_floor_kind[フロアの種類]
##          (街・荒野・固定クエスト・闘技場・広域マップ) のどちらか。
##            1. 場面.by_tag[地形のタグ]
##            2. terrain.by_tag[地形のタグ]
##            3. 場面.by_flag (条件に合う最初の 1 件)
##            4. terrain.by_flag (条件に合う最初の 1 件)
##            5. 場面.by_shape[形状]
##            6. terrain.by_shape[形状]
##            7. 文字のビルボード
##          見つかった定義が "inherit": true なら、その下の候補の上に重ねる (指定した項目だけを変える)。
##   クリーチャー: monsters.by_race[種族 ID] → monsters.by_symbol[文字] → 文字のビルボード
##   床アイテム:  items.by_tval[種別] → 文字のビルボード
## 見つかった定義に mesh も sprite も shape も無ければ、文字のビルボードにその他の指定 (scale 等) を重ねる。
## 定義ファイルが無い・空でも、すべて端末と同じ文字・色のビルボードで描ける。
##
## by_flag は配列で、1 件は { "when": [地形フラグの名前...], "unless": [...], その他の指定 }。
## 地形フラグの名前は HengbandGame.get_terrain_catalog() の traits (TerrainDefinitions.jsonc の flags と同じ綴り)。
## when の名前をすべて持ち、unless の名前を 1 つも持たない地形に合う。
##
## resolve_*() の戻り値 (Dictionary):
##   kind:   "mesh" / "sprite" / "box" / "plane" / "glyph" / "none"
##   form:   形の名前 (terrain_forms.gd、"" なら無し)。params: 解決した定義そのもの (形ごとの項目を読む)
##   mesh / sprite: リソースのパス (kind が mesh / sprite のとき)
##   variants: mesh の候補のパスの配列 (座標で選ぶ。pick_variant())。無ければ []
##   glyph:  文字 (String)。glyph_color: 端末の色の番号
##   scale / height: 数値。color: Color (定義に無ければ端末の色から)
##   sink:   床より下げる量 (グリッド = 1.0。液体の水面など)。既定 0
##   texture: 箱・板に貼るテクスチャの名前 (assets/textures/terrain/<名前>.png)。無ければ ""
##   material: 材質のパラメータ (Dictionary、シェーダーへ渡す)。無ければ {}
##   emission: 発光の強さ (既定 0)。emission_color: 発光の色 (無ければ color)
##   light:  光源 { "radius": グリッド数, "color": "#rrggbb", "energy": 数値 }。無ければ {}
##   overlay_glyph: 箱・板の上に端末の文字のビルボードも立てるか (罠など、文字で見分ける地形)
##   source: どの定義から決まったか ("by_tag" / "by_flag" / "by_shape" / "by_dungeon.by_tag" /
##           "by_floor_kind.by_shape" ... / "by_race" / "by_symbol" / "by_tval" / "fallback")

const DEFAULT_PATH := "res://data/visuals.jsonc"

## ObservedTerrainShape (src/view/observable-world.h) の名前
const SHAPE_NAMES: Array[String] = ["UNKNOWN", "FLOOR", "WALL", "DOOR_CLOSED", "DOOR_OPEN", "STAIRS_UP", "STAIRS_DOWN", "LIQUID", "TREE", "ENTRANCE", "OTHER_PASSABLE", "OTHER_OBSTACLE", "TRAP"]

var definitions: Dictionary = {}
var load_error: String = ""

## get_terrain_catalog() の結果 (id → Dictionary)
var _terrains: Dictionary = {}
## get_dungeon_catalog() の結果 (id → Dictionary)
var _dungeons: Dictionary = {}
## いまの場面: [節の名前 ("by_dungeon" / "by_floor_kind" / ""), キー]
var _scene: Array = ["", ""]
## 端末の色の番号 → Color (HengbandGame.get_term_color)
var _color_provider: Callable = Callable()


## JSONC (// と /* */ のコメント・末尾のカンマを許す JSON) を読む
static func parse_jsonc(text: String) -> Variant:
	var out := ""
	var i := 0
	var in_string := false
	while i < text.length():
		var c := text[i]
		if in_string:
			out += c
			if c == "\\" and i + 1 < text.length():
				out += text[i + 1]
				i += 2
				continue
			if c == "\"":
				in_string = false
			i += 1
			continue
		if c == "\"":
			in_string = true
			out += c
			i += 1
		elif c == "/" and i + 1 < text.length() and text[i + 1] == "/":
			while i < text.length() and text[i] != "\n":
				i += 1
		elif c == "/" and i + 1 < text.length() and text[i + 1] == "*":
			var end := text.find("*/", i + 2)
			i = text.length() if end < 0 else end + 2
		else:
			out += c
			i += 1
	return JSON.parse_string(_strip_trailing_commas(out))


## 末尾のカンマ (", }" / ", ]") を取り除く。文字列の中のカンマはそのまま残す
static func _strip_trailing_commas(text: String) -> String:
	var out := ""
	var i := 0
	var in_string := false
	while i < text.length():
		var c := text[i]
		if in_string:
			out += c
			if c == "\\" and i + 1 < text.length():
				out += text[i + 1]
				i += 2
				continue
			if c == "\"":
				in_string = false
			i += 1
			continue
		if c == "\"":
			in_string = true
		elif c == ",":
			var j := i + 1
			while j < text.length() and text[j] in [" ", "\t", "\n", "\r"]:
				j += 1
			if j < text.length() and (text[j] == "}" or text[j] == "]"):
				i += 1
				continue
		out += c
		i += 1
	return out


func load_definitions(path: String = DEFAULT_PATH) -> bool:
	definitions = {}
	load_error = ""
	if not FileAccess.file_exists(path):
		load_error = "not found: " + path
		return false
	var parsed = parse_jsonc(FileAccess.get_file_as_string(path))
	if not (parsed is Dictionary):
		load_error = "parse error: " + path
		return false
	definitions = parsed
	return true


## 地形の一覧 (HengbandGame.get_terrain_catalog()) を覚える
func set_terrain_catalog(catalog: Array) -> void:
	_terrains = {}
	for entry: Dictionary in catalog:
		_terrains[int(entry["id"])] = entry


## ダンジョンの一覧 (HengbandGame.get_dungeon_catalog()) を覚える
func set_dungeon_catalog(catalog: Array) -> void:
	_dungeons = {}
	for entry: Dictionary in catalog:
		_dungeons[int(entry["id"])] = entry


## いまのフロアを伝える (スナップショットの dungeon_id / floor_kind)。場面が変わったら真を返す
## (呼び出し側は地形の見た目のキャッシュを捨てること)
func set_floor_context(dungeon_id: int, floor_kind: String) -> bool:
	var scene := scene_for(dungeon_id, floor_kind)
	if scene == _scene:
		return false
	_scene = scene
	return true


## フロアから場面を決める: ダンジョンの階はダンジョンのタグ、それ以外はフロアの種類
func scene_for(dungeon_id: int, floor_kind: String) -> Array:
	if floor_kind == "DUNGEON":
		var tag: String = _dungeons.get(dungeon_id, {}).get("tag", "")
		return ["by_dungeon", tag] if tag != "" else ["", ""]
	if floor_kind == "" or floor_kind == "UNKNOWN":
		return ["", ""]
	return ["by_floor_kind", floor_kind]


## いまのフロアが人工物か (ダンジョンの ARTIFICIAL、または街・固定クエスト・闘技場)。
## 壁の作り "auto" が石積みになるか岩肌になるかを決める
func is_artificial_floor() -> bool:
	if _scene[0] == "by_floor_kind":
		return _scene[1] in ["TOWN", "QUEST", "ARENA"]
	if _scene[0] != "by_dungeon":
		return false
	for entry: Dictionary in _dungeons.values():
		if entry.get("tag", "") == _scene[1]:
			return "ARTIFICIAL" in Array(entry.get("traits", PackedStringArray()))
	return false


## いまの場面 ([節の名前, キー])
func current_scene() -> Array:
	return _scene.duplicate()


## いまの場面のダンジョンのフラグの名前 (ダンジョンの階でなければ空)。雰囲気 (atmosphere.gd) に使う
func scene_traits() -> Array:
	if _scene[0] != "by_dungeon":
		return []
	for entry: Dictionary in _dungeons.values():
		if entry.get("tag", "") == _scene[1]:
			return Array(entry.get("traits", PackedStringArray()))
	return []


## いまの場面の名前 (確認・表示用)。場面が無ければ ""
func scene_name() -> String:
	return "" if _scene[0] == "" else "%s.%s" % [_scene[0], _scene[1]]


## 端末の色の番号を Color にする関数を与える (HengbandGame.get_term_color など)
func set_color_provider(provider: Callable) -> void:
	_color_provider = provider


func _term_color(index: int) -> Color:
	return _color_provider.call(index) if _color_provider.is_valid() else Color.WHITE


func _section(name: String, key: String) -> Dictionary:
	var section: Variant = definitions.get(name, {})
	if not (section is Dictionary):
		return {}
	var table: Variant = section.get(key, {})
	return table if table is Dictionary else {}


## 定義 1 件とフォールバックの文字から結果を作る
func _build(entry: Dictionary, source: String, glyph: String, glyph_color: int) -> Dictionary:
	var result := {
		"kind": "glyph",
		"glyph": glyph,
		"glyph_color": glyph_color,
		"scale": float(entry.get("scale", 1.0)),
		"height": float(entry.get("height", 1.0)),
		"color": Color.html(entry["color"]) if entry.has("color") else _term_color(glyph_color),
		"source": source,
		"texture": str(entry.get("texture", "")),
		"overlay_glyph": bool(entry.get("overlay_glyph", false)),
		"sink": float(entry.get("sink", 0.0)),
		"material": entry.get("material", {}) if entry.get("material", {}) is Dictionary else {},
		"emission": float(entry.get("emission", 0.0)),
		"light": entry.get("light", {}) if entry.get("light", {}) is Dictionary else {},
		"variants": entry.get("variants", []) if entry.get("variants", []) is Array else [],
	}
	if entry.has("emission_color"):
		result["emission_color"] = Color.html(entry["emission_color"])
	else:
		result["emission_color"] = result["color"]
	# 形 (#10051 段階 3、terrain_forms.gd)。shape はタイル表示などで形を使わないときの代わりの形
	result["form"] = str(entry.get("form", ""))
	result["params"] = entry
	if entry.has("mesh"):
		result["kind"] = "mesh"
		result["mesh"] = entry["mesh"]
	elif entry.has("sprite"):
		result["kind"] = "sprite"
		result["sprite"] = entry["sprite"]
	elif entry.has("shape"):
		result["kind"] = entry["shape"]
	elif result["form"] != "":
		result["kind"] = "plane"
	return result


## 地形の見た目を決める。terrain_id が -1 (未知) なら kind = "none"
func resolve_terrain(terrain_id: int, fallback_glyph: String = "", fallback_color: int = 1) -> Dictionary:
	if terrain_id < 0:
		return { "kind": "none", "source": "unknown" }
	var info: Dictionary = _terrains.get(terrain_id, {})
	var glyph: String = info.get("symbol", fallback_glyph)
	var color: int = info.get("symbol_color", fallback_color)
	var candidates := terrain_candidates(info)
	if candidates.is_empty():
		return _build({}, "fallback", glyph, color)
	# "inherit": true の定義は、その下の候補の上に重ねる
	var merged: Dictionary = {}
	var source: String = candidates[0][0]
	for candidate: Array in candidates:
		var entry: Dictionary = candidate[1]
		for key in entry:
			if key != "inherit" and not merged.has(key):
				merged[key] = entry[key]
		if not bool(entry.get("inherit", false)):
			break
	return _build(merged, source, glyph, color)


## 地形 1 件に合う定義を、優先する順に [出どころ, 定義] の配列で返す (resolve_terrain の解決の順番)
func terrain_candidates(info: Dictionary) -> Array:
	var tag: String = info.get("tag", "")
	var traits: Array = Array(info.get("traits", PackedStringArray()))
	var shape: int = info.get("shape", 0)
	var shape_name: String = SHAPE_NAMES[shape] if shape < SHAPE_NAMES.size() else ""
	var scene := _scene_section()
	var scene_prefix: String = _scene[0] + "."
	var global: Dictionary = definitions.get("terrain", {}) if definitions.get("terrain", {}) is Dictionary else {}
	var candidates: Array = []
	_append_keyed(candidates, scene, "by_tag", tag, scene_prefix)
	_append_keyed(candidates, global, "by_tag", tag, "")
	_append_flag_match(candidates, scene, traits, scene_prefix)
	_append_flag_match(candidates, global, traits, "")
	_append_keyed(candidates, scene, "by_shape", shape_name, scene_prefix)
	_append_keyed(candidates, global, "by_shape", shape_name, "")
	return candidates


## いまの場面の定義 (terrain.by_dungeon[タグ] / terrain.by_floor_kind[種類])。無ければ {}
func _scene_section() -> Dictionary:
	if _scene[0] == "":
		return {}
	var table := _section("terrain", _scene[0])
	var scene: Variant = table.get(_scene[1], {})
	return scene if scene is Dictionary else {}


static func _append_keyed(candidates: Array, owner: Dictionary, section: String, key: String, prefix: String) -> void:
	if key == "":
		return
	var table: Variant = owner.get(section, {})
	if table is Dictionary and table.has(key) and table[key] is Dictionary:
		candidates.append([prefix + section, table[key]])


static func _append_flag_match(candidates: Array, owner: Dictionary, traits: Array, prefix: String) -> void:
	var rules: Variant = owner.get("by_flag", [])
	if not (rules is Array):
		return
	for rule: Variant in rules:
		if rule is Dictionary and matches_traits(rule, traits):
			var entry: Dictionary = rule.duplicate()
			entry.erase("when")
			entry.erase("unless")
			candidates.append([prefix + "by_flag", entry])
			return


## by_flag の 1 件が地形フラグの一覧に合うか (when をすべて持ち、unless を 1 つも持たない)
static func matches_traits(rule: Dictionary, traits: Array) -> bool:
	var when: Variant = rule.get("when", [])
	var unless: Variant = rule.get("unless", [])
	if not (when is Array) or (when as Array).is_empty():
		return false
	for name: Variant in when:
		if not traits.has(str(name)):
			return false
	if unless is Array:
		for name: Variant in unless:
			if traits.has(str(name)):
				return false
	return true


## 座標とダンジョン ID から決まる 0 以上の整数 (見た目の変化に使う。ゲームの乱数は使わない)
static func position_hash(x: int, y: int, salt: int = 0) -> int:
	var h := (x * 73856093) ^ (y * 19349663) ^ (salt * 83492791)
	h &= 0xFFFFFFFF
	h = ((h >> 16) ^ h) * 0x45d9f3b
	h &= 0xFFFFFFFF
	h = ((h >> 16) ^ h) * 0x45d9f3b
	h &= 0xFFFFFFFF
	return (h >> 16) ^ h


## 候補 (variants) から座標で 1 つ選ぶ。候補が無ければ ""
static func pick_variant(variants: Array, x: int, y: int, salt: int = 0) -> String:
	if variants.is_empty():
		return ""
	return str(variants[position_hash(x, y, salt) % variants.size()])


## クリーチャーの見た目を決める (creature: スナップショットの creatures の 1 件)
## 幻覚中 (race_id = -1) は種族が分からないので "?" のビルボード
func resolve_creature(creature: Dictionary) -> Dictionary:
	var race_id: int = creature.get("race_id", -1)
	if race_id < 0:
		return _build({}, "fallback", "?", 10)
	var glyph: String = creature.get("symbol", "?")
	var color: int = creature.get("symbol_color", 1)
	var by_race := _section("monsters", "by_race")
	if by_race.has(str(race_id)):
		return _build(by_race[str(race_id)], "by_race", glyph, color)
	var by_symbol := _section("monsters", "by_symbol")
	if by_symbol.has(glyph):
		return _build(by_symbol[glyph], "by_symbol", glyph, color)
	return _build({}, "fallback", glyph, color)


## 床アイテムの見た目を決める (tval: スナップショットの object_tvals。0 は不明)
func resolve_item(tval: int, fallback_glyph: String, fallback_color: int) -> Dictionary:
	var by_tval := _section("items", "by_tval")
	if tval > 0 and by_tval.has(str(tval)):
		return _build(by_tval[str(tval)], "by_tval", fallback_glyph, fallback_color)
	return _build({}, "fallback", fallback_glyph, fallback_color)


## 2D タイルセット上のタイルの範囲 (タイル表示中は symbols の色・文字がタイルの行・列になる)
static func tile_region(tile_row: int, tile_col: int, cell_size: Vector2i) -> Rect2i:
	return Rect2i((tile_col & 0x7F) * cell_size.x, (tile_row & 0x7F) * cell_size.y, cell_size.x, cell_size.y)
