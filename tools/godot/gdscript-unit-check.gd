extends SceneTree

## GDScript 側の純粋な補助関数の確認 (セーブ不要。CI でも実行する)
## 使い方: godot --headless --path godot_project --script "$PWD"/tools/godot/gdscript-unit-check.gd
const I = preload("res://scripts/input_intents.gd")
const VisualCatalog = preload("res://scripts/visual_catalog.gd")
const ItemWindow = preload("res://scripts/item_window.gd")
const DungeonView = preload("res://scripts/dungeon_view_3d.gd")
const SheetView = preload("res://scripts/character_sheet_view.gd")
const Forms = preload("res://scripts/terrain_forms.gd")
const Materials = preload("res://scripts/terrain_materials.gd")
const Atmo = preload("res://scripts/atmosphere.gd")
func _initialize() -> void:
	var ok := true
	var cases := [
		[I.rotate_direction(8, 0.0), 8], [I.rotate_direction(8, PI / 2), 6], [I.rotate_direction(8, PI), 2],
		[I.rotate_direction(6, -PI / 2), 8], [I.rotate_direction(7, PI / 4), 8], [I.rotate_direction(5, 1.0), 5],
		[I.direction_from_vector(Vector2(0, -1)), 8], [I.direction_from_vector(Vector2(1, 1)), 3],
		[I.direction_from_vector(Vector2(-1, 0)), 4], [I.direction_from_vector(Vector2.ZERO), 0],
		[I.world_to_floor(I.floor_to_world(Vector2i(12, 34))), Vector2i(12, 34)],
	]
	# 見た目の定義 (#9297)
	var parsed = VisualCatalog.parse_jsonc('{ // c\n "a": "x//y", /* b */ "b": [1, 2,], }')
	cases.append([parsed, { "a": "x//y", "b": [1.0, 2.0] }])
	var vc := VisualCatalog.new()
	cases.append([vc.load_definitions(), true])
	vc.set_terrain_catalog([
		{ "id": 1, "tag": "FLOOR", "shape": 1, "symbol": ".", "symbol_color": 1 },
		{ "id": 2, "tag": "PERMANENT", "shape": 2, "symbol": "#", "symbol_color": 1 },
		{ "id": 3, "tag": "NO_SUCH", "shape": 0, "symbol": "x", "symbol_color": 3 },
	])
	cases.append([vc.resolve_terrain(1)["source"], "by_shape"])
	cases.append([vc.resolve_terrain(1)["kind"], "plane"])
	cases.append([vc.resolve_terrain(2)["source"], "by_tag"])
	cases.append([vc.resolve_terrain(2)["height"], 1.2])
	cases.append([vc.resolve_terrain(3)["kind"], "glyph"])
	cases.append([vc.resolve_terrain(3)["glyph"], "x"])
	cases.append([vc.resolve_terrain(-1)["kind"], "none"])
	cases.append([vc.resolve_creature({ "race_id": 5, "symbol": "D", "symbol_color": 4 })["source"], "by_symbol"])
	cases.append([vc.resolve_creature({ "race_id": 5, "symbol": "D", "symbol_color": 4 })["scale"], 1.8])
	cases.append([vc.resolve_creature({ "race_id": 5, "symbol": "k", "symbol_color": 4 })["kind"], "glyph"])
	cases.append([vc.resolve_creature({ "race_id": -1 })["glyph"], "?"])
	cases.append([VisualCatalog.tile_region(0x83, 0x82, Vector2i(16, 16)), Rect2i(32, 48, 16, 16)])
	# 地形のテクスチャ
	cases.append([vc.resolve_terrain(1)["texture"], "floor"])
	# 地図の上に重ねた一覧 (OVERLAY_MENU) の間も 3D を見せ、範囲は get_screen_state() の overlay_* から作る
	const VS = preload("res://scripts/screen_overlay.gd")
	var overlay_state := { "state": 4, "overlay_x": 2, "overlay_y": 1, "overlay_w": 30, "overlay_h": 8 }
	cases.append([[VS.shows_map_view(overlay_state, true), VS.shows_map_view(overlay_state, false), VS.shows_map_view({ "state": 5 }, true), VS.shows_map_view({ "state": 1 }, false), VS.shows_map_view({}, true)], [true, false, false, true, false]])
	# 一覧の範囲が求まらない (大きさ 0) なら、窓に写せないので端末を見せる
	cases.append([VS.shows_map_view({ "state": 4, "overlay_w": 0, "overlay_h": 0 }, true), false])
	cases.append([VS.overlay_rect({ "state": 4, "overlay_x": 13, "overlay_y": 1, "overlay_w": 40, "overlay_h": 8 }), Rect2i(13, 1, 40, 8)])
	cases.append([VS.overlay_rect({ "state": 1, "overlay_x": 13, "overlay_y": 1, "overlay_w": 40, "overlay_h": 8 }), Rect2i()])
	# 一覧の窓は端末と同じ位置に置き、画面の右端・下端からはみ出さないよう寄せる
	const SB = preload("res://scripts/status_sidebar.gd")
	cases.append([SB.overlay_position(Rect2i(13, 1, 40, 8), Vector2(10, 20), Vector2(400, 160), Vector2(1280, 800)), Vector2(130, 28)])
	cases.append([SB.overlay_position(Rect2i(100, 30, 40, 8), Vector2(10, 20), Vector2(400, 160), Vector2(1280, 800)), Vector2(876, 800 - SB.BOTTOM_MARGIN - 160)])
	# 射線の印の色: クリーチャーの位置で当たり、その先は薄く、壁で止まる最後の印は赤
	var path_colors := DungeonView.target_path_colors(4, 1, true)
	cases.append([path_colors.map(func(c): return c), [DungeonView.PATH_COLOR, DungeonView.PATH_CREATURE_COLOR, DungeonView.PATH_BEYOND_COLOR, DungeonView.PATH_BLOCKED_COLOR]])
	cases.append([DungeonView.target_path_colors(2, -1, false).map(func(c): return c), [DungeonView.PATH_COLOR, DungeonView.PATH_COLOR]])
	# カーソルを出している間のカメラはプレイヤーとカーソルの中間を見る
	cases.append([DungeonView.camera_focus(Vector3(0, 0, 0), Vector3(10, 0, 4), true), Vector3(5, 0, 2)])
	cases.append([DungeonView.camera_focus(Vector3(1, 0, 1), Vector3(10, 0, 4), false), Vector3(1, 0, 1)])
	# 照準中は両方が収まるまで引く (寄っていても 10 マス先のカーソルが画面に入る)。近ければ利用者の距離のまま
	cases.append([DungeonView.targeting_camera_distance(4.0, Vector3(0, 0, 0), Vector3(0, 0, 10), 0.0, 50.0, 1.6) > 10.0, true])
	cases.append([DungeonView.targeting_camera_distance(22.0, Vector3(0, 0, 0), Vector3(1, 0, 0), 0.0, 50.0, 1.6), 22.0])
	# FPS モード (#8805): 向きは 45 度単位に揃え、前方は北が 0・時計回り
	cases.append([is_equal_approx(DungeonView.snap_yaw(0.5), PI / 4), true])
	cases.append([is_equal_approx(DungeonView.snap_yaw(-0.1), 0.0), true])
	cases.append([DungeonView.forward_vector(0.0).is_equal_approx(Vector3(0, 0, -1)), true])
	cases.append([DungeonView.forward_vector(PI / 2).is_equal_approx(Vector3(1, 0, 0)), true])
	cases.append([DungeonView.forward_vector(PI).is_equal_approx(Vector3(0, 0, 1)), true])
	# 東を向いているとき、前 (8) は東 (6)、左 (4) は北 (8)
	cases.append([I.rotate_direction(8, DungeonView.snap_yaw(PI / 2)), 6])
	cases.append([I.rotate_direction(4, DungeonView.snap_yaw(PI / 2)), 8])
	cases.append([is_equal_approx(DungeonView.disc_color(Color(1, 0, 0)).a, DungeonView.DISC_ALPHA), true])
	cases.append([DungeonView.disc_color(Color(0, 0, 0)).r > 0.0, true])
	# タイトル画面 (#9317): 画像は左下の左半分、ボタンは右下の右半分、news は画像の上で終わる
	const Title = preload("res://scripts/title_layout.gd")
	var title_vp := Vector2(1494, 885)
	var title_rect: Rect2 = Title.title_image_rect(title_vp, 1560.0 / 1393.0)
	var buttons_rect: Rect2 = Title.button_area_rect(title_vp, Title.BUTTON_SIZE, 2, Title.BUTTON_SEPARATION)
	var news_rect: Rect2 = Title.news_area_rect(title_vp, title_rect)
	cases.append([title_rect.end.x <= title_vp.x * 0.5, true])
	# サブタイトルの下のバージョンの表記が画面の下端 (余白) に届く
	cases.append([is_equal_approx(Title.version_rect(title_rect).end.y, title_vp.y - Title.MARGIN), true])
	cases.append([buttons_rect.position.x >= title_vp.x * 0.5 and is_equal_approx(buttons_rect.end.x, title_vp.x - Title.MARGIN) and is_equal_approx(buttons_rect.end.y, title_vp.y - Title.MARGIN), true])
	cases.append([news_rect.end.y < Title.title_content_top(title_rect) and news_rect.position.y >= 0.0, true])
	# news は区切りの「*」の行より後ろだけを出す (先頭の空行も除く)
	cases.append([Title.news_body("\n  ****\n\n  ****\n\n  Based on Moria\n\n  URL\n"), "  Based on Moria\n\n  URL"])
	cases.append([Title.news_body("no stars\n"), "no stars"])
	# 狭い画面で news が入りきらなければ入る行数までにする (タイトル画像に被せない)
	cases.append([[Title.news_visible_lines(48.0, 12.0, 18), Title.news_visible_lines(400.0, 12.0, 18), Title.news_visible_lines(-5.0, 12.0, 18)], [4, 18, 0]])
	# 狭い画面でもボタンは右半分からはみ出さない
	cases.append([Title.button_area_rect(Vector2(800, 600), Title.BUTTON_SIZE, 2, Title.BUTTON_SEPARATION).end.x <= 800.0 - Title.MARGIN + 0.01, true])
	# 起動時の演出 (#9319): ロゴは画面の中央で横幅 33%。キーで飛ぶ先はロゴ → 標語 → タイトル
	const Splash = preload("res://scripts/splash_sequence.gd")
	var logo_rect: Rect2 = Splash.logo_rect(title_vp, 1200.0 / 525.0)
	cases.append([is_equal_approx(logo_rect.size.x, title_vp.x * 0.33) and logo_rect.get_center().is_equal_approx(title_vp * 0.5), true])
	cases.append([Splash.logo_rect(Vector2(2000, 300), 1200.0 / 525.0).size.y <= 300.0 * Splash.LOGO_MAX_HEIGHT_RATIO + 0.01, true])
	cases.append([[Splash.skip_target(Splash.Phase.LOGO), Splash.skip_target(Splash.Phase.MOTTO), Splash.skip_target(Splash.Phase.TITLE)], [Splash.Phase.MOTTO, Splash.Phase.DONE, Splash.Phase.DONE]])
	# 標語は収まるときは縮めず、収まらないときは画面の横幅 (余白を除く) に合わせて縮める
	cases.append([[Splash.motto_font_scale(500.0, 1280.0), is_equal_approx(Splash.motto_font_scale(704.0, 400.0), (400.0 - Splash.MOTTO_MARGIN * 2.0) / 704.0), Splash.motto_font_scale(0.0, 100.0)], [1.0, true, 1.0]])
	# ロード一覧 (#9320): 並べ替え・見出しを押したときの向き・プレイ時間の表示
	const SaveListHelper = preload("res://scripts/save_list.gd")
	var saves := [
		{ "name": "b", "level": 16, "race": "ドラコニアン", "play_time": 64 },
		{ "name": "a", "level": 1, "race": "人間", "play_time": -1 },
		{ "name": "c", "level": -1, "race": "", "play_time": 7200 },
		{ "name": "d", "level": 16, "race": "エルフ", "play_time": 5 },
	]
	var names_of := func(list: Array) -> Array: return list.map(func(e: Dictionary) -> String: return e["name"])
	cases.append([names_of.call(SaveListHelper.sort_entries(saves, SaveListHelper.Column.LEVEL, false)), ["b", "d", "a", "c"]])
	cases.append([names_of.call(SaveListHelper.sort_entries(saves, SaveListHelper.Column.LEVEL, true)), ["a", "b", "d", "c"]])
	cases.append([names_of.call(SaveListHelper.sort_entries(saves, SaveListHelper.Column.PLAY_TIME, true)), ["d", "b", "c", "a"]])
	cases.append([names_of.call(SaveListHelper.sort_entries(saves, SaveListHelper.Column.NAME, false)), ["d", "c", "b", "a"]])
	cases.append([SaveListHelper.next_sort(SaveListHelper.Column.LEVEL, false, SaveListHelper.Column.LEVEL), [SaveListHelper.Column.LEVEL, true]])
	cases.append([SaveListHelper.next_sort(SaveListHelper.Column.LEVEL, false, SaveListHelper.Column.NAME), [SaveListHelper.Column.NAME, true]])
	cases.append([SaveListHelper.next_sort(SaveListHelper.Column.NAME, true, SaveListHelper.Column.PLAY_TIME), [SaveListHelper.Column.PLAY_TIME, false]])
	cases.append([[SaveListHelper.format_play_time(64), SaveListHelper.format_play_time(36125), SaveListHelper.format_play_time(-1)], ["0:01:04", "10:02:05", "?"]])
	cases.append([[SaveListHelper.cell_text(saves[2], SaveListHelper.Column.LEVEL), SaveListHelper.cell_text(saves[2], SaveListHelper.Column.RACE)], ["?", "?"]])
	# 末尾のカンマは取り除くが、文字列の中のカンマは残す
	cases.append([VisualCatalog.parse_jsonc('{ "mesh": "res://a,}.tres", "b": [1, ], }'), { "mesh": "res://a,}.tres", "b": [1.0] }])
	# 見つけた罠 (TRAP) は板に端末の文字を重ねる
	var trap_vc := VisualCatalog.new()
	trap_vc.definitions = VisualCatalog.parse_jsonc('{ "terrain": { "by_shape": { "TRAP": { "shape": "plane", "overlay_glyph": true } } } }')
	trap_vc.set_terrain_catalog([{ "id": 7, "tag": "TRAP_X", "shape": VisualCatalog.SHAPE_NAMES.find("TRAP"), "symbol": "^", "symbol_color": 3 }])
	var trap_visual := trap_vc.resolve_terrain(7)
	cases.append([[trap_visual["kind"], trap_visual["overlay_glyph"], trap_visual["glyph"]], ["plane", true, "^"]])
	cases.append([VisualCatalog.SHAPE_NAMES.find("TRAP"), 12])
	# タイル表示中の symbols (最上位ビット付きのタイルの行・列) は床アイテムの文字に使わない
	cases.append([DungeonView.item_fallback_symbol(0x85, 0x90), [DungeonView.ITEM_TILE_FALLBACK_GLYPH, DungeonView.ITEM_TILE_FALLBACK_COLOR]])
	cases.append([DungeonView.item_fallback_symbol(11, 0x21), ["!", 11]])
	cases.append([DungeonView.item_fallback_symbol(0, 0), [DungeonView.ITEM_TILE_FALLBACK_GLYPH, DungeonView.ITEM_TILE_FALLBACK_COLOR]])
	cases.append([DungeonView.collect_texture_names({ "terrain": { "by_shape": { "A": { "texture": "x" }, "B": {} }, "by_tag": { "C": { "texture": "y" }, "D": { "texture": "x" } } } }), ["x", "y"]])
	var texture_names := DungeonView.collect_texture_names(vc.definitions)
	var defined_materials: Dictionary = vc.definitions.get("materials", {})
	for name in texture_names:
		var source := Materials.resolve_source(name, defined_materials)
		cases.append([[name, source["kind"] != "missing", Materials.load_image(source["files"].get("albedo", "")) != null], [name, true, true]])
	cases.append([texture_names.size() >= 10, true])
	# 材質 (#10051 段階 4): 出どころの順番 (PBR の組 → 生成テクスチャ → fallback)、層の組み立て、法線・色合い
	cases.append([Materials.resolve_source("zz_none", { "zz_none": { "fallback": "door" } }).get("name"), "door"])
	cases.append([Materials.resolve_source("zz_none", { "zz_none": { "fallback": "door" } }).get("kind"), "generated"])
	# 同梱した CC0 の PBR の組 (assets/CREDITS.md) は 4 枚とも揃っている
	var wall_source := Materials.resolve_source("wall", {})
	cases.append([[wall_source["kind"], wall_source["files"].keys().size()], ["pbr", 4]])
	cases.append([Materials.resolve_source("zz_a", { "zz_a": { "fallback": "zz_b" }, "zz_b": { "fallback": "zz_a" } }).get("kind"), "missing"])
	cases.append([Materials.resolve_source("wall", { "wall": { "fallback": "floor" } }).get("name"), "wall"])
	var pbr_dir := "user://material-check/"
	DirAccess.make_dir_recursive_absolute(pbr_dir + "zz_pbr")
	var pbr_albedo := Image.create(64, 64, false, Image.FORMAT_RGB8)
	pbr_albedo.fill(Color(0.6, 0.3, 0.2))
	pbr_albedo.save_png(pbr_dir + "zz_pbr/albedo.png")
	var pbr_rough := Image.create(64, 64, false, Image.FORMAT_RGB8)
	pbr_rough.fill(Color(0.5, 0.5, 0.5))
	pbr_rough.save_png(pbr_dir + "zz_pbr/roughness.png")
	var pbr_source := Materials.resolve_source("zz_pbr", {}, pbr_dir)
	cases.append([[pbr_source["kind"], pbr_source["files"].has("roughness"), pbr_source["files"].has("normal")], ["pbr", true, false]])
	var built := Materials.build(["zz_pbr", "zz_missing"] as Array[String], {}, pbr_dir)
	cases.append([[built["layers"], built["albedo"].size(), built["normal"].size(), built["orm"].size(), built["size"]], [{ "zz_pbr": 1 }, 2, 2, 2, 64]])
	cases.append([is_equal_approx(built["tints"][1], Materials.PBR_DEFAULT_TINT), true])
	cases.append([built["orm"][1].get_pixel(3, 3).g8 in [127, 128], true])
	DirAccess.copy_absolute(Materials.TEXTURE_DIR + "wall.png", pbr_dir + "wall.png")
	var mixed := Materials.build(["zz_pbr", "wall"] as Array[String], { "wall": { "roughness": 0.5 } }, pbr_dir)
	cases.append([[mixed["size"], mixed["albedo"][1].get_width(), mixed["albedo"][2].get_width(), mixed["tints"][2]], [128, 128, 128, 1.0]])
	cases.append([mixed["orm"][2].get_pixel(0, 0).g8 in [127, 128], true])
	var flat := Image.create(8, 8, false, Image.FORMAT_RGB8)
	flat.fill(Color(0.5, 0.5, 0.5))
	var flat_n := Materials.height_to_normal(flat, 2.0).get_pixel(4, 4)
	cases.append([[flat_n.r8 in [127, 128], flat_n.g8 in [127, 128], flat_n.b8 >= 254], [true, true, true]])
	var ramp := Image.create(16, 16, false, Image.FORMAT_RGB8)
	for y in 16:
		for x in 16:
			ramp.set_pixel(x, y, Color(x / 16.0, x / 16.0, x / 16.0))
	var ramp_n := Materials.height_to_normal(ramp, 20.0).get_pixel(8, 8)
	cases.append([[ramp_n.r8 < 120, ramp_n.g8 in [127, 128]], [true, true]])
	cases.append([Materials.tint_color(Color(1, 0, 0), 0.5), Color(1, 0.5, 0.5)])
	cases.append([Materials.tint_color(Color(0.2, 0.4, 0.6), 1.0).is_equal_approx(Color(0.2, 0.4, 0.6)), true])
	# 雰囲気 (#10051 段階 5): 既定 → default → by_trait → 場面の順に重ね、day / night で昼夜を分ける
	var atmo_defs := { "atmosphere": {
		"default": { "ambient": 0.4 },
		"by_trait": { "DARKNESS": { "ambient": 0.2, "fog_density": 0.05 }, "ALWAYS_LIGHT": { "ambient": 0.6 } },
		"by_dungeon": { "ZZ": { "fog_color": "#102030", "particles": "ash" } },
		"by_floor_kind": { "TOWN": { "ambient": 0.45, "day": { "sky": true }, "night": { "ambient": 0.2 } } },
		"particle_types": { "ash": { "amount": 50 } },
	} }
	var atmo := Atmo.resolve(atmo_defs, ["by_dungeon", "ZZ"], ["DARKNESS"], true)
	cases.append([[atmo["ambient"], atmo["fog_density"], atmo["fog_color"], atmo["particles"], atmo["sun"]], [0.2, 0.05, "#102030", "ash", 0.7]])
	# フラグは場面の前に重ねる。フラグの順に後のものが勝つ
	cases.append([Atmo.resolve(atmo_defs, ["by_dungeon", "ZZ"], ["DARKNESS", "ALWAYS_LIGHT"], true)["ambient"], 0.6])
	# ダンジョンの階でなければフラグを使わない
	cases.append([Atmo.resolve(atmo_defs, ["by_floor_kind", "TOWN"], ["DARKNESS"], true)["ambient"], 0.45])
	cases.append([[Atmo.resolve(atmo_defs, ["by_floor_kind", "TOWN"], [], true)["sky"], Atmo.resolve(atmo_defs, ["by_floor_kind", "TOWN"], [], false)["sky"]], [true, false]])
	cases.append([Atmo.resolve(atmo_defs, ["by_floor_kind", "TOWN"], [], false)["ambient"], 0.2])
	cases.append([Atmo.resolve({}, ["", ""], [], true), Atmo.DEFAULTS])
	cases.append([[Atmo.resolve_particles(atmo_defs, "ash")["amount"], Atmo.resolve_particles(atmo_defs, "ash")["direction"], Atmo.resolve_particles(atmo_defs, "").is_empty()], [50, "down", true]])
	var atmo_env := Environment.new()
	var atmo_sun := DirectionalLight3D.new()
	Atmo.apply(atmo_env, atmo_sun, Atmo.resolve(atmo_defs, ["by_floor_kind", "TOWN"], [], true))
	cases.append([[atmo_env.background_mode, atmo_env.fog_enabled, is_equal_approx(atmo_env.ambient_light_color.r, 0.45)], [Environment.BG_SKY, false, true]])
	Atmo.apply(atmo_env, atmo_sun, atmo)
	cases.append([[atmo_env.background_mode, atmo_env.fog_enabled, atmo_env.fog_light_color.to_html(false)], [Environment.BG_COLOR, true, "102030"]])
	atmo_sun.free()
	var atmo_particles := Atmo.make_particles(Atmo.resolve_particles(atmo_defs, "ash"))
	cases.append([[atmo_particles.amount, atmo_particles.local_coords, atmo_particles.direction], [50, false, Vector3.DOWN]])
	atmo_particles.free()
	# 同梱の定義: 試験のダンジョンの雰囲気と、使っているパーティクルの種類がすべてあること
	var shipped_atmo: Dictionary = vc.definitions.get("atmosphere", {})
	for tag in ["VOLCANO", "FOREST", "SNOW_FIELD", "GLASS_CASTLE", "HELL"]:
		cases.append([[tag, shipped_atmo.get("by_dungeon", {}).has(tag)], [tag, true]])
	for scene_key in ["by_dungeon", "by_floor_kind"]:
		for scene_name in shipped_atmo.get(scene_key, {}):
			var shipped := Atmo.resolve(vc.definitions, [scene_key, scene_name], [], true)
			var pname := str(shipped.get("particles", ""))
			cases.append([[scene_name, pname == "" or not Atmo.resolve_particles(vc.definitions, pname).is_empty()], [scene_name, true]])
	# 場面 (ダンジョン・フロアの種類) と地形フラグによる解決 (#10051)
	var scene_vc := VisualCatalog.new()
	scene_vc.definitions = VisualCatalog.parse_jsonc("""{ "terrain": {
		"by_shape": { "WALL": { "shape": "box", "texture": "wall", "height": 1.0 }, "FLOOR": { "shape": "plane", "texture": "floor" } },
		"by_tag": { "RUBBLE": { "shape": "box", "height": 0.5 } },
		"by_flag": [
			{ "when": ["LAVA", "DEEP"], "shape": "plane", "sink": 0.1, "emission": 2.0, "emission_color": "#ff0000", "light": { "radius": 1 } },
			{ "when": ["LAVA"], "shape": "plane", "sink": 0.04 },
			{ "when": ["ICE"], "unless": ["MOVE"], "shape": "box", "texture": "ice" } ],
		"by_dungeon": { "VOLCANO": {
			"by_tag": { "RUBBLE": { "shape": "box", "height": 0.3 } },
			"by_flag": [ { "when": ["LAVA"], "inherit": true, "color": "#112233" } ],
			"by_shape": { "WALL": { "inherit": true, "color": "#445566" } } } },
		"by_floor_kind": { "TOWN": { "by_shape": { "FLOOR": { "shape": "plane", "texture": "flagstone" } } } } } }""")
	scene_vc.set_terrain_catalog([
		{ "id": 1, "tag": "GRANITE", "shape": 2, "symbol": "#", "symbol_color": 1, "traits": PackedStringArray(["WALL"]) },
		{ "id": 2, "tag": "DEEP_LAVA", "shape": 7, "symbol": "~", "symbol_color": 3, "traits": PackedStringArray(["MOVE", "LAVA", "DEEP", "GLOW"]) },
		{ "id": 3, "tag": "SHALLOW_LAVA", "shape": 7, "symbol": "~", "symbol_color": 3, "traits": PackedStringArray(["MOVE", "LAVA", "SHALLOW"]) },
		{ "id": 4, "tag": "RUBBLE", "shape": 11, "symbol": ":", "symbol_color": 1, "traits": PackedStringArray([]) },
		{ "id": 5, "tag": "ICE_WALL", "shape": 11, "symbol": "#", "symbol_color": 1, "traits": PackedStringArray(["ICE"]) },
		{ "id": 6, "tag": "ICE_FLOOR", "shape": 1, "symbol": ".", "symbol_color": 1, "traits": PackedStringArray(["ICE", "MOVE", "FLOOR"]) },
		{ "id": 7, "tag": "FLOOR", "shape": 1, "symbol": ".", "symbol_color": 1, "traits": PackedStringArray(["MOVE", "FLOOR"]) },
	])
	scene_vc.set_dungeon_catalog([{ "id": 8, "tag": "VOLCANO", "traits": PackedStringArray(["CAVE"]) }, { "id": 1, "tag": "ANGBAND" }])
	# 場面が無いときは全体の定義だけ
	var deep := scene_vc.resolve_terrain(2)
	cases.append([[deep["source"], deep["sink"], deep["emission"], deep["emission_color"], deep["light"]], ["by_flag", 0.1, 2.0, Color.html("#ff0000"), { "radius": 1.0 }]])
	cases.append([[scene_vc.resolve_terrain(3)["sink"], scene_vc.resolve_terrain(3)["emission"]], [0.04, 0.0]])
	cases.append([[scene_vc.resolve_terrain(5)["texture"], scene_vc.resolve_terrain(6)["source"]], ["ice", "by_shape"]])
	cases.append([scene_vc.resolve_terrain(4)["height"], 0.5])
	# 火山の階: 場面の定義が優先され、inherit は下の候補に重なる
	cases.append([scene_vc.set_floor_context(8, "DUNGEON"), true])
	cases.append([scene_vc.set_floor_context(8, "DUNGEON"), false])
	cases.append([scene_vc.scene_name(), "by_dungeon.VOLCANO"])
	cases.append([scene_vc.resolve_terrain(4)["height"], 0.3])
	var volcano_wall := scene_vc.resolve_terrain(1)
	cases.append([[volcano_wall["source"], volcano_wall["kind"], volcano_wall["texture"], volcano_wall["color"]], ["by_dungeon.by_shape", "box", "wall", Color.html("#445566")]])
	var volcano_lava := scene_vc.resolve_terrain(2)
	cases.append([[volcano_lava["source"], volcano_lava["sink"], volcano_lava["color"], volcano_lava["emission_color"]], ["by_dungeon.by_flag", 0.1, Color.html("#112233"), Color.html("#ff0000")]])
	# 定義の無いダンジョン・ダンジョン以外のフロア
	scene_vc.set_floor_context(1, "DUNGEON")
	cases.append([[scene_vc.scene_name(), scene_vc.resolve_terrain(1)["source"]], ["by_dungeon.ANGBAND", "by_shape"]])
	scene_vc.set_floor_context(0, "TOWN")
	cases.append([[scene_vc.scene_name(), scene_vc.resolve_terrain(7)["texture"]], ["by_floor_kind.TOWN", "flagstone"]])
	scene_vc.set_floor_context(99, "DUNGEON")
	cases.append([scene_vc.scene_name(), ""])
	# 実際の定義: ガラスの城のガラスの床は全体の by_flag の上に場面の色が重なる
	var real_vc := VisualCatalog.new()
	cases.append([real_vc.load_definitions(), true])
	real_vc.set_terrain_catalog([
		{ "id": 1, "tag": "GLASS_FLOOR", "shape": 1, "symbol": ".", "symbol_color": 1, "traits": PackedStringArray(["MOVE", "FLOOR", "GLASS"]) },
		{ "id": 2, "tag": "FLOOR", "shape": 1, "symbol": ".", "symbol_color": 1, "traits": PackedStringArray(["MOVE", "FLOOR"]) },
	])
	real_vc.set_dungeon_catalog([{ "id": 20, "tag": "GLASS_CASTLE" }])
	real_vc.set_floor_context(20, "DUNGEON")
	var glass_floor := real_vc.resolve_terrain(1)
	cases.append([[glass_floor["source"], glass_floor["texture"], glass_floor["color"]], ["by_dungeon.by_flag", "glass", Color.html("#bcd8e6")]])
	cases.append([real_vc.resolve_terrain(2)["color"], Color.html("#bcd8e6")])
	cases.append([VisualCatalog.matches_traits({ "when": [] }, ["A"]), false])
	cases.append([VisualCatalog.matches_traits({ "when": ["A", "B"] }, ["A"]), false])
	cases.append([VisualCatalog.matches_traits({ "when": ["A"], "unless": ["B"] }, ["A", "B"]), false])
	# 座標のハッシュは決まった値で、候補を偏りなく選ぶ
	cases.append([VisualCatalog.position_hash(3, 4, 8), VisualCatalog.position_hash(3, 4, 8)])
	cases.append([VisualCatalog.position_hash(3, 4, 8) >= 0, true])
	var picked := {}
	for y in 16:
		for x in 16:
			picked[VisualCatalog.pick_variant(["a", "b", "c"], x, y, 8)] = true
	cases.append([picked.size(), 3])
	cases.append([VisualCatalog.pick_variant([], 1, 2), ""])
	cases.append([DungeonView.collect_texture_names(scene_vc.definitions), ["wall", "floor", "ice", "flagstone"]])
	# 地形の形 (#10051 段階 3): 壁の側面は外を向き、外に出た角だけを落とす
	var wall_none := Forms.wall_mesh(0.28, 0.0, 0).surface_get_arrays(0)
	var wall_all := Forms.wall_mesh(0.28, 0.0, Forms.NORTH | Forms.EAST | Forms.SOUTH | Forms.WEST).surface_get_arrays(0)
	cases.append([_outward_ratio(wall_none), 1.0])
	cases.append([_outward_ratio(wall_all), 1.0])
	cases.append([_outward_ratio(Forms.get_mesh("door_slab").surface_get_arrays(0)), 1.0])
	cases.append([_outward_ratio(Forms.get_mesh("tree_trunk").surface_get_arrays(0)), 1.0])
	var blob := Forms.Builder.new()
	var blob_rng := RandomNumberGenerator.new()
	blob_rng.seed = 5
	Forms._blob(blob, blob_rng, Vector3(0, 0.3, 0), Vector3(0.3, 0.2, 0.3), 0.15)
	cases.append([_outward_ratio(blob.commit().surface_get_arrays(0)), 1.0])
	cases.append([_corner_cut(wall_none), false])
	cases.append([_corner_cut(wall_all), true])
	cases.append([_corner_cut(Forms.wall_mesh(0.28, 0.0, Forms.NORTH | Forms.EAST).surface_get_arrays(0)), true])
	cases.append([_corner_cut(Forms.wall_mesh(0.28, 0.0, Forms.NORTH).surface_get_arrays(0)), false])
	# すべてのメッシュのキーが作れる
	var keys := ["liquid_plane", "tree_trunk", "canopy_conifer", "door_frame", "door_slab", "stairs_up_steps", "stairs_down_rim",
		"stairs_down_well", "stairs_down_steps", "entrance_frame", "entrance_doorway", "entrance_awning", "wall_rock_5", "wall_glass_0"]
	for v in Forms.VARIANT_COUNT:
		keys.append_array(["canopy_round_%d" % v, "grass_%d" % v, "thorn_%d" % v, "flower_stems_%d" % v, "flower_heads_%d" % v, "rubble_%d" % v, "rubble_small_%d" % v])
	var missing := keys.filter(func(k: String) -> bool: return Forms.get_mesh(k) == null)
	cases.append([missing, []])
	cases.append([Forms.get_mesh("wall_unknown_0"), null])
	# 置き方: 壁は作りと外に面した向きでメッシュを選び、人工物なら石積みになる
	var ctx := { "pos": Vector2i(3, 4), "hash": 0, "exposed": Forms.SOUTH, "solid": Forms.EAST | Forms.WEST, "height": 1.0, "artificial": false }
	cases.append([Forms.place("wall", { "style": "auto" }, ctx)[0][0], "wall_rock_4"])
	ctx["artificial"] = true
	cases.append([Forms.place("wall", { "style": "auto" }, ctx)[0][0], "wall_masonry_4"])
	cases.append([Forms.wall_style({ "style": "glass", "material": { "transparency": 0.45 } }, false)["alpha"], 0.55])
	# 液体は sink だけ下げ、足元の床は敷かない
	var liquid: Array = Forms.place("liquid", { "sink": 0.1 }, ctx)
	cases.append([[liquid[0][0], is_equal_approx(liquid[0][1].origin.y, -0.1), Forms.has_ground("liquid", {})], ["liquid_plane", true, false]])
	# 扉は隣の壁 (東西) に渡す。南北の壁なら 90 度回す。開いた扉は板を回し、壊れた扉は床に倒す
	var door: Array = Forms.place("door", { "state": "closed" }, ctx)
	cases.append([[door[0][0], door[1][0], door[0][1].basis.x.is_equal_approx(Vector3.RIGHT)], ["door_frame", "door_slab", true]])
	ctx["solid"] = Forms.NORTH | Forms.SOUTH
	cases.append([Forms.place("door", { "state": "closed" }, ctx)[0][1].basis.x.is_equal_approx(Vector3(0, 0, -1)), true])
	var open_slab: Transform3D = Forms.place("door", { "state": "open" }, ctx)[1][1]
	var broken_slab: Transform3D = Forms.place("door", { "state": "broken" }, ctx)[1][1]
	cases.append([[absf(open_slab.basis.y.y - 1.0) < 0.001, absf(broken_slab.basis.y.y) < 0.001], [true, true]])
	# 階段: 上りは段だけ、下りは縁・穴・段で、足元の床は敷かない
	cases.append([Forms.place("stairs", { "direction": "up" }, ctx).map(func(p: Array) -> String: return p[0]), ["stairs_up_steps"]])
	cases.append([Forms.place("stairs", { "direction": "down" }, ctx).map(func(p: Array) -> String: return p[0]), ["stairs_down_rim", "stairs_down_well", "stairs_down_steps"]])
	cases.append([Forms.has_ground("stairs", { "direction": "down" }), false])
	# 草むらは density の割合のグリッドにだけ置く (座標のハッシュで決まる)
	var placed_tufts := 0
	for y in 20:
		for x in 20:
			ctx["hash"] = VisualCatalog.position_hash(x, y, 7)
			if not Forms.place("grass", { "density": 0.35 }, ctx).is_empty():
				placed_tufts += 1
	cases.append([placed_tufts > 80 and placed_tufts < 200, true])
	ctx["hash"] = 12345
	cases.append([Forms.place("tree", {}, ctx), Forms.place("tree", {}, ctx)])
	cases.append([Forms.place("flower", {}, ctx).map(func(p: Array) -> String: return p[2]), ["ground_plant", "main"]])
	# 端末の矩形を格子の行に直す (全角の右半分 0 は前の字の幅、色は下位 4 ビット)
	var region_lines := SheetView.region_to_lines({ "cols": 4, "rows": 2,
		"chars": PackedInt32Array([0x8150, 0, 65, 32, 32, 32, 32, 32]), "colors": PackedByteArray([0x11, 0x21, 3, 0, 0, 0, 0, 0]) })
	cases.append([region_lines.size(), 2])
	cases.append([region_lines[0]["cols"], PackedInt32Array([0, 2])])
	cases.append([region_lines[0]["widths"], PackedByteArray([2, 1])])
	cases.append([region_lines[0]["colors"], PackedByteArray([1, 3])])
	cases.append([region_lines[1]["chars"].size(), 0])
	# メッセージ・持ち物・装備のウィンドウ
	var white := func(_c: int) -> Color: return Color(1, 1, 1)
	cases.append([ItemWindow.escape_bbcode("a[b]c"), "a[lb]b]c"])
	cases.append([ItemWindow.format_messages({ "messages": PackedStringArray(["x", "[y]"]) }), "x\n[lb]y]"])
	cases.append([ItemWindow.clamp_position(Vector2(-5, 900), Vector2(100, 50), Vector2(400, 300)), Vector2(0, 276)])
	cases.append([ItemWindow.clamp_position(Vector2(380, 10), Vector2(100, 50), Vector2(400, 300)), Vector2(300, 10)])
	var item := { "label": "a", "name": "Dagger", "symbol": "|", "symbol_color": 1, "color": 1, "weight_text": "1.2 lb" }
	cases.append([ItemWindow.format_item_line("a", item, white), "a) [color=#ffffff]|[/color] [color=#ffffff]Dagger[/color]  [color=#a0a0a0]1.2 lb[/color]"])
	cases.append([ItemWindow.format_weight_footer({ "total_weight": 123, "weight_limit": 1500 }).contains("12.3 lb / 150.0 lb"), true])
	cases.append([ItemWindow.format_weight_footer({ "total_weight": 123, "weight_limit": 1500, "total_weight_text": "  5.6 kg", "weight_limit_text": " 68.0 kg" }).contains("5.6 kg / 68.0 kg"), true])
	cases.append([ItemWindow.format_inventory({}, white), ""])
	cases.append([ItemWindow.format_inventory({ "pack": [item], "total_weight": 12, "weight_limit": 100 }, white).contains("Dagger"), true])
	var equip := ItemWindow.format_equipment({ "equipment": [
		{ "label": "a", "slot_name": "Wielding", "can_equip": true, "item": item },
		{ "label": "b", "slot_name": "Shooting", "can_equip": true, "item": null },
		{ "label": "c", "slot_name": "Tail", "can_equip": false, "item": null },
	] }, white)
	cases.append([equip.split("\n").size(), 3])
	cases.append([equip.contains("(なし: Shooting)") and equip.contains("装備できない部位: Tail"), true])
	# 性能 (#10051 段階 6): 範囲の AABB・遠くで消す細かいメッシュ・視錐台の判定・影の距離
	var chunk_box := DungeonView.chunk_aabb()
	var half_chunk := DungeonView.CHUNK_SIZE * 0.5
	cases.append([chunk_box.has_point(Vector3(half_chunk - 0.01, 0.0, -half_chunk + 0.01)) and chunk_box.has_point(Vector3(0, 2.5, 0)) and chunk_box.has_point(Vector3(0, -1.0, 0)), true])
	cases.append([chunk_box.has_point(Vector3(half_chunk + DungeonView.CHUNK_MARGIN + 0.5, 0.0, 0.0)), false])
	cases.append([[DungeonView.is_detail_mesh("grass_3"), DungeonView.is_detail_mesh("flower_heads_0"), DungeonView.is_detail_mesh("rubble_small_2"), DungeonView.is_detail_mesh("thorn")], [true, true, true, true]])
	cases.append([[DungeonView.is_detail_mesh("rubble_1"), DungeonView.is_detail_mesh("wall_rock_5"), DungeonView.is_detail_mesh("canopy_round_2"), DungeonView.is_detail_mesh("liquid_plane")], [false, false, false, false]])
	cases.append([DungeonView.layer_id("grass_1|form", 7), "grass_1|form@7"])
	# 外向きの法線を持つ 6 面 (-5 <= x, z <= 5、0 <= y <= 10 の箱) で視錐台の判定を確かめる
	# (Camera3D.get_frustum() はワールドの中でしか使えず、Projection の面の取り出しは GDScript に無い)
	var frustum_planes := [Plane(Vector3.RIGHT, 5), Plane(Vector3.LEFT, 5), Plane(Vector3.UP, 10), Plane(Vector3.DOWN, 0), Plane(Vector3.BACK, 5), Plane(Vector3.FORWARD, 5)]
	cases.append([DungeonView.aabb_in_frustum(AABB(Vector3(4, -1, -1), Vector3(2, 2, 2)), frustum_planes), true])
	cases.append([DungeonView.aabb_in_frustum(AABB(Vector3(500, -1, 500), Vector3(2, 2, 2)), frustum_planes), false])
	cases.append([DungeonView.aabb_in_frustum(AABB(Vector3(-1, 20, -1), Vector3(2, 2, 2)), frustum_planes), false])
	cases.append([DungeonView.shadow_distance(40.0) > DungeonView.shadow_distance(22.0) and DungeonView.shadow_distance(22.0) > 22.0, true])
	for c in cases:
		if c[0] != c[1]:
			ok = false
			print("NG ", c)
	print("RESULT: ", "OK" if ok else "NG")
	quit(0 if ok else 1)


## 三角形の面の法線のうち、メッシュの重心から外を向くものの割合 (凸に近い形の確認用)
static func _outward_ratio(arrays: Array) -> float:
	var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
	var center := Vector3.ZERO
	for v in vertices:
		center += v
	center /= vertices.size()
	var outward := 0
	var faces := vertices.size() / 3
	for f in faces:
		var a := vertices[f * 3]
		var b := vertices[f * 3 + 1]
		var c := vertices[f * 3 + 2]
		if Forms.face_normal(a, b, c).dot((a + b + c) / 3.0 - center) > -0.0001:
			outward += 1
	return float(outward) / faces


## 壁のメッシュの北東の角 (0.5, -0.5) が落とされているか
static func _corner_cut(arrays: Array) -> bool:
	for v: Vector3 in arrays[Mesh.ARRAY_VERTEX]:
		if v.y < 0.01 and v.x > 0.49 and v.z < -0.49:
			return false
	return true
