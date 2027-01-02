extends SceneTree

## 3D の地図ビュー (#9298) を実ゲームで確かめる
##
## 使い方:
##   HB_SAVE=<使い捨てのセーブファイル> godot --headless --path godot_project --script "$PWD"/tools/godot/dungeon-view-runtime-check.gd
##
## headless では描画はされないが、ノード・MultiMesh のインスタンスは作られるので、
## 置いた数がスナップショットと一致するか、地図以外の画面で隠れるか、移動に追従するかを確かめる。
## 全体の作り直しと差分の反映にかかった時間も表示する。

const VisualCatalog = preload("res://scripts/visual_catalog.gd")
const InputIntents = preload("res://scripts/input_intents.gd")

var resized_from := Vector2i.ZERO
var inventory_first_line := ""
var save_path := OS.get_environment("HB_SAVE")
var game: Node = null
var view: Control = null
var ih: Node = null
var phase := 0
var status_before := false
var phase_frame := 0
var ok := true
var start_player := Vector2i.ZERO


func _initialize() -> void:
	var gs = root.get_node("GameState")
	gs.save_path = save_path
	# 画面の大きさの変化などで設定が保存されるので、利用者の設定ファイルを書き換えないよう別の場所へ向ける
	gs.config_path = "user://runtime-check-config.cfg"
	gs.layout_data = {}
	gs.use_map_view = true
	gs.use_atmosphere_particles = true  # 保存された設定に依らず、パーティクルの確認を出る状態から始める
	root.size = Vector2i(1280, 800)
	change_scene_to_file("res://scenes/main.tscn")


func check(label: String, cond: bool, detail: String = "") -> void:
	ok = ok and cond
	print("%s %s %s" % ["OK" if cond else "NG", label, detail])


func expected_counts() -> Dictionary:
	var vc := VisualCatalog.new()
	vc.load_definitions()
	vc.set_terrain_catalog(game.get_terrain_catalog())
	var s: Dictionary = game.get_world_snapshot()
	var terrain: PackedInt32Array = s["terrain"]
	var flags: PackedByteArray = s["flags"]
	var boxes := 0
	var planes := 0
	var forms := 0
	var items := 0
	var terrain_glyphs := 0
	vc.set_dungeon_catalog(game.get_dungeon_catalog())
	vc.set_floor_context(int(s["dungeon_id"]), str(s.get("floor_kind", "")))
	var tiles: bool = view._use_tiles
	for i in terrain.size():
		var visual := vc.resolve_terrain(terrain[i])
		var kind: String = visual["kind"]
		if kind != "none" and visual.get("form", "") != "" and not tiles:
			forms += 1
		elif kind == "box":
			boxes += 1
		elif kind == "glyph":
			terrain_glyphs += 1
		elif kind != "none":
			planes += 1
		if kind != "glyph" and kind != "none" and visual.get("overlay_glyph", false):
			terrain_glyphs += 1
		# 見つけた床アイテムは地形を知らないグリッドにも描く
		if (flags[i] & 8) != 0:
			items += 1
	return { "boxes": boxes, "planes": planes, "forms": forms, "creatures": s["creatures"].size(), "items": items, "terrain_glyphs": terrain_glyphs, "player": Vector2i(s["player_x"], s["player_y"]) }


func _process(_delta: float) -> bool:
	phase_frame += 1
	if game == null:
		var scene = current_scene
		if scene and scene.has_node("HengbandGame"):
			game = scene.get_node("HengbandGame")
			ih = scene.get_node("HengbandGame/InputHandler")
			view = scene.find_child("DungeonView3D", true, false)
		return false
	if phase_frame % 30 == 0:
		game.set_sub_window_size(0, 100, 36)
	if Time.get_ticks_msec() > 200000:
		print("RESULT: timeout")
		OS.kill(OS.get_process_id())
	match phase:
		0:
			if not game.get_player_status().is_empty() and phase_frame > 120:
				ih.inject_key(0x1B)
				ih.inject_key(0x12)
				_next()
		1:
			if phase_frame == 90:
				check("view exists", view != null)
				check("visible on the map", view.visible)
				var sidebar = current_scene.status_sidebar
				var sidebar_text := ""
				for line in sidebar._view._lines:
					sidebar_text += "".join(line["chars"]) + "\n"
				check("status sidebar shown with the map", sidebar.visible and sidebar_text.contains("HP"), sidebar_text.replace("\n", " | "))
				view.flush_pending_forms()
				var got: Dictionary = view.count_instances()
				var want := expected_counts()
				check("instances match the snapshot", got["boxes"] == want["boxes"] and got["planes"] == want["planes"] and got["forms"] == want["forms"] and got["creatures"] == want["creatures"] and got["items"] == want["items"] and got["terrain_glyphs"] == want["terrain_glyphs"], "got=%s want=%s" % [got, want])
				print("full build %.1f ms" % view.last_full_build_ms)
				# 範囲の分割 (#10051 段階 6): 範囲は地図を覆い、どのグリッドのインスタンスも元の場所に置かれる
				var chunk_size: int = view.CHUNK_SIZE
				var want_chunks := ceili(float(view._width) / chunk_size) * ceili(float(view._height) / chunk_size)
				check("chunks cover the map", view._box_chunks.size() == want_chunks and view._plane_chunks.size() == want_chunks, "chunks=%d want=%d" % [view._box_chunks.size(), want_chunks])
				# headless では MultiMesh のインスタンスの変換を読み戻せないので、グリッド → 範囲・置き場所の対応を確かめる
				# (どのグリッドも自分の範囲の中にあり、範囲の中の置き場所は重ならない)
				var placement_misses: Array = []
				var used_slots := {}
				var half := chunk_size * 0.5
				# 全グリッドを見ると街 (242 四方) で長いフレームになり、後の確認の時間がずれるので 5 つおきに見る
				for i in range(0, view._grid_kind.size(), 5):
					var chunk: int = view._chunk_of(i)
					var key: int = chunk * chunk_size * chunk_size + view._slot_in_chunk(i)
					var center := Vector3(i % view._width + 0.5, 0.0, i / view._width + 0.5)
					var local: Vector3 = center - view._chunk_origins[chunk]
					if used_slots.has(key) or absf(local.x) > half or absf(local.z) > half:
						placement_misses.append(i)
					used_slots[key] = true
				check("grids have their own slot inside their chunk", placement_misses.is_empty(), "checked=%d misses=%s" % [used_slots.size(), placement_misses.slice(0, 5)])
				var detail_layers := 0
				var lod_ok := true
				for id: String in view._form_layers:
					var layer = view._form_layers[id]
					var detail: bool = view.is_detail_mesh(id.get_slice("|", 0))
					if detail:
						detail_layers += 1
					if (layer.node.visibility_range_end > 0.0) != detail:
						lod_ok = false
				check("only small details fade out in the distance", lod_ok, "detail layers=%d" % detail_layers)
				# 雰囲気 (#10051 段階 5): いまの場面と昼夜から決めたものが当たっていて、パーティクルは設定で切れる
				var snapshot: Dictionary = game.get_world_snapshot()
				check("snapshot has is_daytime", snapshot.has("is_daytime"))
				const AtmosphereScript = preload("res://scripts/atmosphere.gd")
				var want_atmo := AtmosphereScript.resolve(view.catalog.definitions, view.catalog.current_scene(), view.catalog.scene_traits(), bool(snapshot.get("is_daytime", true)))
				var atmo: Dictionary = view.current_atmosphere()
				check("atmosphere matches the scene", atmo == want_atmo, "scene=%s got=%s want=%s" % [view.catalog.scene_name(), atmo, want_atmo])
				check("fog follows the atmosphere", is_equal_approx(got["fog"], float(want_atmo["fog_density"])), "fog=%s" % got["fog"])
				var want_particles := str(want_atmo["particles"]) != ""
				check("particles follow the atmosphere", (got["particles"] > 0) == want_particles, "particles=%s" % got["particles"])
				view.set_particles_enabled(false)
				check("particles can be turned off", view.count_instances()["particles"] == 0)
				view.set_particles_enabled(true)
				check("particles come back", (view.count_instances()["particles"] > 0) == want_particles)
				print("atmosphere scene=%s fog=%.3f particles=%d daytime=%s" % [view.catalog.scene_name(), got["fog"], got["particles"], snapshot.get("is_daytime")])
				# マウスでの選択: 板の面 (液体は sink だけ下げてある) の中心を指すと、そのグリッドが選ばれる
				var picked := 0
				var sunk := 0
				var pick_misses: Array = []
				var viewport_rect := Rect2(Vector2.ZERO, view.get_viewport().get_visible_rect().size)
				for i in view._grid_kind.size():
					if not view.is_flat_surface(i):
						continue
					var grid := Vector2i(i % view._width, i / view._width)
					var sink: float = view.grid_sink(i)
					# 中心と、縁の近くの 4 点 (面を下げた分のずれは縁で出る)
					# 縁の隣の面が高ければ、縁はその面に隠れて見えない (隣が選ばれるのが正しい) ので数えない
					for offset: Vector2 in [Vector2(0.5, 0.5), Vector2(0.5, 0.03), Vector2(0.5, 0.97), Vector2(0.03, 0.5), Vector2(0.97, 0.5)]:
						var side := Vector2i(roundi(offset.x * 2.0 - 1.0), roundi(offset.y * 2.0 - 1.0))
						var neighbor := grid + side
						if side != Vector2i.ZERO and neighbor.x >= 0 and neighbor.y >= 0 and neighbor.x < view._width and neighbor.y < view._height:
							if view.grid_sink(neighbor.y * view._width + neighbor.x) < sink:
								continue
						var surface := Vector3(grid.x + offset.x, -sink, grid.y + offset.y)
						if view._camera.is_position_behind(surface):
							continue
						var screen: Vector2 = view._camera.unproject_position(surface)
						if not viewport_rect.has_point(screen):
							continue
						picked += 1
						if sink > 0.0:
							sunk += 1
						var got_grid: Vector2i = view.pick_floor(screen)
						if got_grid != grid:
							pick_misses.append("%s->%s" % [grid, got_grid])
				check("picking selects the grid under the cursor", picked > 0 and pick_misses.is_empty(), "picked=%d sunk=%d misses=%s" % [picked, sunk, pick_misses.slice(0, 5)])
				# 光源 (#9299): プレイヤーの光の届く範囲は光源の半径に合わせる
				var snap: Dictionary = game.get_world_snapshot()
				var radius: int = snap["player_light_radius"]
				# 盲目なら光は置かない (スナップショットの半径は光源の値のまま)
				var blind: bool = snap.get("player_blind", false)
				var expected_light := 0.0 if blind or radius == 0 else radius + 0.75
				check("player light follows the light radius", is_equal_approx(got["player_light"], expected_light), "radius=%d blind=%s range=%s" % [radius, blind, got["player_light"]])
				var lit_creatures := 0
				for c in snap["creatures"]:
					if c["light_radius"] > 0:
						lit_creatures += 1
				check("creature lights", got["creature_lights"] == mini(lit_creatures, 16), "lights=%d lit creatures=%d" % [got["creature_lights"], lit_creatures])
				# 明るさの段階: 視界内で明るい / 暗い / 記憶だけ が色で区別されること
				var DV = load("res://scripts/dungeon_view_3d.gd")
				var base := Color(0.8, 0.6, 0.4)
				var c_lit: Color = DV.grid_color(base, 1 | 2 | 4, false)
				var c_dark: Color = DV.grid_color(base, 1 | 2, false)
				var c_memory: Color = DV.grid_color(base, 1, false)
				var c_blind: Color = DV.grid_color(base, 1 | 2 | 4, true)
				check("brightness levels", c_lit.v > c_dark.v and c_dark.v > c_memory.v and c_blind == c_memory, "lit=%s dark=%s memory=%s" % [c_lit, c_dark, c_memory])
				start_player = want["player"]
				ih.inject_key(0x69) # i: 持ち物
		2:
			pass
	if phase == 1 and phase_frame == 150:
		# 地図の上に重ねる一覧 (持ち物) は 3D のまま、半透明の窓に写す
		check("still visible in the inventory", view.visible)
		var overlay = current_scene.status_overlay_menu
		var state: Dictionary = game.get_screen_state()
		var rect := Rect2i(state["overlay_x"], state["overlay_y"], state["overlay_w"], state["overlay_h"])
		var term = current_scene.status_sidebar._terminal
		# 端末のマスの座標で切り出す (get_row_text() は全角の右半分を詰めるので、桁と文字の位置がずれる)。
		# 空白と全角の右半分 (0) は窓の側でも数えないので除く
		var region: Dictionary = term.get_region(rect.position.x, rect.position.y, rect.size.x, rect.size.y)
		var expected := ""
		for ch in region["chars"]:
			if ch != 0 and ch != 0x20:
				expected += char(ch)
		var mirrored := ""
		for line in overlay._view._lines:
			mirrored += "".join(line["chars"]).replace(" ", "")
		check("inventory shown in the overlay window", overlay.visible and rect.has_area() and mirrored != "" and mirrored == expected, "rect=%s mirror=\"%s\" term=\"%s\"" % [rect, mirrored, expected])
		# 一覧を開いたまま端末の大きさを変える (Godot スレッドから頼み、ゲームスレッドが入力待ちの合間に反映する)。
		# 比べる基準の画面と大きさが合わず一覧の範囲が求まらないので、窓には写さず端末へ戻す
		resized_from = Vector2i(term.get_cols(), term.get_rows())
		# 一覧の 1 行目の先頭 (縮めても切れない部分) を覚えておく
		var first_row: Dictionary = term.get_region(rect.position.x, rect.position.y, mini(rect.size.x, 16), 1)
		inventory_first_line = ""
		for ch in first_row["chars"]:
			if ch != 0 and ch != 0x20:
				inventory_first_line += char(ch)
		game.set_sub_window_size(0, resized_from.x - 4, resized_from.y)
	if phase == 1 and phase_frame == 170:
		var term = current_scene.status_sidebar._terminal
		var state: Dictionary = game.get_screen_state()
		check("resizing during a list goes back to the terminal", not view.visible and not current_scene.status_overlay_menu.visible and term.get_cols() == resized_from.x - 4, "visible=%s state=%s cols=%d" % [view.visible, state, term.get_cols()])
		# 大きさを変えた後も、キーを押す前から端末に一覧が描き直されている
		var screen := ""
		for y in term.get_rows():
			screen += term.get_row_text(y).replace(" ", "")
		check("the list is redrawn after resizing", screen.contains(inventory_first_line), "first=\"%s\" screen=\"%s\"" % [inventory_first_line, screen])
		ih.inject_key(0x1B)
		game.set_sub_window_size(0, resized_from.x, resized_from.y)
		# 全画面の表示 (キャラクター情報) は従来どおり端末に戻す
		ih.inject_key(0x43)
	if phase == 1 and phase_frame == 180:
		check("hidden in the character sheet", not view.visible)
		check("status sidebar hidden in the character sheet", not current_scene.status_sidebar.visible)
		check("overlay window hidden in the character sheet", not current_scene.status_overlay_menu.visible)
		ih.inject_key(0x1B)
	if phase == 1 and phase_frame == 210:
		check("visible again on the map", view.visible)
		check("status sidebar shown again", current_scene.status_sidebar.visible)
		check("overlay window hidden on the map", not current_scene.status_overlay_menu.visible)
		# 下端の状態バーは端末の最下行と同じ中身 (空なら隠す)
		var bar = current_scene.status_bottom_bar
		var term = current_scene.status_sidebar._terminal
		var last_row: String = term.get_row_text(term.get_rows() - 1).strip_edges()
		var bar_text := ""
		for line in bar._view._lines:
			bar_text += " ".join(line["chars"])
		check("status bottom bar mirrors the last row", bar.visible == (last_row != "") and bar_text.replace(" ", "") == last_row.replace(" ", ""), "row=\"%s\" visible=%s" % [last_row, bar.visible])
		game.walk(6)
	if phase == 1 and phase_frame == 300:
		var want := expected_counts()
		view.flush_pending_forms()
		var got: Dictionary = view.count_instances()
		check("instances still match after moving", got["boxes"] == want["boxes"] and got["planes"] == want["planes"] and got["forms"] == want["forms"] and got["creatures"] == want["creatures"], "got=%s want=%s" % [got, want])
		var label_pos: Vector3 = view._player_token.position
		check("player token follows", Vector2i(int(floor(label_pos.x)), int(floor(label_pos.z))) == want["player"], "label=%s player=%s start=%s" % [label_pos, want["player"], start_player])
		# クリーチャーとプレイヤーは立体の文字と足元の円で描く。影を落とすのはプレイヤーと、
		# 視界内でプレイヤーに近いクリーチャーだけ (#10051 段階 6)
		var tokens: Array = [view._player_token]
		tokens.append_array(view._creature_tokens.values())
		var tokens_ok := true
		var casters := 0
		var shadow_misses: Array = []
		for token: Node3D in tokens:
			var glyph: MeshInstance3D = token.get_node("Glyph")
			var disc: MeshInstance3D = token.get_node("Disc")
			if not (glyph.mesh is TextMesh and (glyph.mesh as TextMesh).text != "" and disc.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_OFF and (glyph.material_override as StandardMaterial3D).next_pass != null):
				tokens_ok = false
			var grid: Vector2i = InputIntents.world_to_floor(token.position)
			var near: bool = maxi(absi(grid.x - view._player.x), absi(grid.y - view._player.y)) <= view.SHADOW_CASTER_RADIUS
			var want_shadow: bool = token == view._player_token or (near and bool(token.get_meta("in_view", false)))
			var casts := glyph.cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_ON
			if casts:
				casters += 1
			if casts != want_shadow:
				shadow_misses.append(grid)
		check("creature tokens are outlined extruded text with a ground disc", tokens_ok, "tokens=%d" % tokens.size())
		check("only the player and nearby creatures in view cast shadows", shadow_misses.is_empty() and view._player_token.get_node("Glyph").cast_shadow == GeometryInstance3D.SHADOW_CASTING_SETTING_ON, "casters=%d/%d misses=%s" % [casters, tokens.size(), shadow_misses.slice(0, 5)])
		var item_shadows := 0
		for token: Node3D in view._item_labels.values():
			if (token.get_node("Glyph") as GeometryInstance3D).cast_shadow != GeometryInstance3D.SHADOW_CASTING_SETTING_OFF:
				item_shadows += 1
		check("floor items cast no shadows", item_shadows == 0, "items=%d casting=%d" % [view._item_labels.size(), item_shadows])
		# 床アイテムは床に寝かせた立体の文字 (表が上を向く)
		var items_ok := true
		for token: Node3D in view._item_labels.values():
			var item_glyph: MeshInstance3D = token.get_node("Glyph")
			if not (item_glyph.mesh is TextMesh and absf(item_glyph.global_basis.z.normalized().y - 1.0) < 0.01):
				items_ok = false
		check("floor items lie flat as extruded text", items_ok, "items=%d" % view._item_labels.size())
		print("last diff update %.2f ms for %d grids" % [view.last_update_ms, view.last_changed_grids])
		# 1 行目のメッセージ: 階の雰囲気 (^F) を出して、写しが端末の 1 行目と一致するか
		ih.inject_key(0x06)
	if phase == 1 and phase_frame == 360:
		var term = current_scene.status_sidebar._terminal
		var msg = current_scene.status_message_line
		var row0: String = term.get_row_text(0).strip_edges()
		var msg_text := ""
		for line in msg._view._lines:
			msg_text += "".join(line["chars"])
		check("message line mirrors the first row", row0 != "" and msg.visible and msg_text == row0.replace(" ", ""), "row0=\"%s\" mirror=\"%s\"" % [row0, msg_text])
		# 下のバーの「3D」ボタンで切り替える (ステータスパネル・項目ウィンドウには波及しない)
		var button: Button = current_scene.map_view_button
		status_before = current_scene.get_node("StatusLayer/StatusPanel").visible
		check("3D button reflects the setting", button != null and button.button_pressed)
		ih.inject_key(0x1B)
		button.button_pressed = false
	if phase == 1 and phase_frame == 400:
		check("3D button turns the map view off", not view.visible and not root.get_node("GameState").use_map_view and not current_scene.status_sidebar.visible)
		check("3D button leaves the status panel alone", current_scene.get_node("StatusLayer/StatusPanel").visible == status_before)
		current_scene.get_node("ConfigLayer/BottomBar/ItemWindowButton0").pressed.emit()
		current_scene.map_view_button.button_pressed = true
	if phase == 1 and phase_frame == 440:
		check("3D button turns the map view on again", view.visible and root.get_node("GameState").use_map_view)
		check("M button leaves the status panel alone", current_scene.get_node("StatusLayer/StatusPanel").visible == status_before)
		current_scene.get_node("ConfigLayer/BottomBar/ItemWindowButton0").pressed.emit()
		# ターゲットの選択 (*): 3D のまま照準の輪と、プレイヤーからの射線を描く
		ih.inject_key(0x2A)
	if phase == 1 and phase_frame == 480:
		var state: Dictionary = game.get_screen_state()
		var markers: Dictionary = view.get_target_markers()
		var path: PackedInt32Array = state["target_path"]
		var reaches: bool = path.size() >= 2 and Vector2i(path[path.size() - 2], path[path.size() - 1]) == markers["cursor"]
		check("targeting keeps the map view", view.visible and state["state"] == 3, "state=%d" % state["state"])
		check("cursor ring at the target", markers["cursor_shown"] and markers["cursor"] == Vector2i(state["cursor_x"], state["cursor_y"]), "markers=%s" % markers)
		# 狙えるクリーチャーがいないとカーソルはプレイヤーのマスから始まり、射線は空になる
		var on_player: bool = markers["cursor"] == view._player
		var path_ok: bool = path.is_empty() if on_player else (markers["path_marks"] > 0 and (reaches or state["target_path_blocked"]))
		check("target path drawn to the cursor", markers["path_marks"] == path.size() / 2 and path_ok, "marks=%d path=%s blocked=%s on_player=%s" % [markers["path_marks"], path, state["target_path_blocked"], on_player])
		ih.inject_key(0x1B)
		# 見るコマンド (l): 照準の輪だけで射線は描かない
		ih.inject_key(0x6C)
	if phase == 1 and phase_frame == 520:
		var markers: Dictionary = view.get_target_markers()
		check("look shows only the cursor", markers["cursor_shown"] and markers["path_marks"] == 0, "markers=%s" % markers)
		ih.inject_key(0x1B)
		ih.inject_key(0x1B)
	if phase == 1 and phase_frame == 560:
		var markers: Dictionary = view.get_target_markers()
		check("cursor hidden back on the map", not markers["cursor_shown"] and markers["path_marks"] == 0, "markers=%s" % markers)
		print("RESULT: ", "OK" if ok else "NG")
		OS.kill(OS.get_process_id())
	return false


func _next() -> void:
	phase += 1
	phase_frame = 0
