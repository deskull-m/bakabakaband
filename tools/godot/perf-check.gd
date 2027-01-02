extends SceneTree

## 3D の地図ビューの性能を測る (#10051 段階 6)
##
## 使い方 (ゲームの処理時間と範囲の分割の効き目だけなら headless で測れる):
##   HB_SAVE=<使い捨てのセーブ> godot --headless --path godot_project --script "$PWD"/tools/godot/perf-check.gd
## 描画の数 (描画の呼び出し・物体・三角形) とフレームの時間も測るときは、描画できる環境で動かす:
##   HB_SAVE=<セーブ> xvfb-run -s "-screen 0 1280x800x24" godot --rendering-driver opengl3 \
##     --path godot_project --script "$PWD"/tools/godot/perf-check.gd
##
## 視点 (見下ろし・引いた見下ろし・FPS の 4 方向) ごとに、次を "PERF" の行で出す。
## - chunks / in_frustum: 地形の範囲 (箱・板・形の層) の数と、カメラに入る数 (この値は描画しなくても決まる)
## - instances_in_frustum: カメラに入る範囲の地形のインスタンスの数
## - shadow_casters: 影を落とすクリーチャー・アイテムの数
## - frame_ms avg / p95: フレームの時間 (headless では待ち時間を含むので目安にならない)
## - draw_calls / objects / primitives: 3D の地図ビューの描画の数 (描画できる環境だけ。headless では 0)
## - shadow_draw_calls / shadow_objects: 影の描画の数 (同上)
## 全体の作り直しと、プレイヤーが 1 歩動いたときの差分の反映にかかった時間 (最大) も出す。
##
## HB_PERF_FRAMES=<数> で視点ごとに測るフレームの数を変える (既定 60)。
## HB_PERF_BUDGET_MS=<ミリ秒> を付けると、どれかの視点のフレームの時間 (p95) が超えたら NG にする。

var save_path := OS.get_environment("HB_SAVE")
var frames_per_pose := int(OS.get_environment("HB_PERF_FRAMES")) if OS.get_environment("HB_PERF_FRAMES") != "" else 60
var budget_ms := float(OS.get_environment("HB_PERF_BUDGET_MS")) if OS.get_environment("HB_PERF_BUDGET_MS") != "" else 0.0
var game: Node = null
var view: Control = null
var ih: Node = null
var phase := 0
var phase_frame := 0
var ok := true
var poses := [
	{ "name": "overhead", "first_person": false, "distance": 22.0, "yaw": 0.0 },
	{ "name": "overhead_far", "first_person": false, "distance": 40.0, "yaw": 0.0 },
	{ "name": "fps_north", "first_person": true, "yaw": 0.0 },
	{ "name": "fps_east", "first_person": true, "yaw": PI / 2.0 },
	{ "name": "fps_south", "first_person": true, "yaw": PI },
	{ "name": "fps_west", "first_person": true, "yaw": -PI / 2.0 },
]
var pose_index := 0
var frame_times: Array[float] = []
var render_samples: Array = []
var last_tick := 0
var step_max_ms := 0.0
var step_grids := 0


func _initialize() -> void:
	var gs = root.get_node("GameState")
	gs.save_path = save_path
	gs.config_path = "user://runtime-check-config.cfg"
	gs.layout_data = {}
	gs.use_map_view = true
	gs.use_atmosphere_particles = true
	root.size = Vector2i(1280, 800)
	change_scene_to_file("res://scenes/main.tscn")


func check(label: String, cond: bool, detail: String = "") -> void:
	ok = ok and cond
	print("%s %s %s" % ["OK" if cond else "NG", label, detail])


func _process(_delta: float) -> bool:
	phase_frame += 1
	if game == null:
		var scene = current_scene
		if scene and scene.has_node("HengbandGame"):
			game = scene.get_node("HengbandGame")
			ih = scene.get_node("HengbandGame/InputHandler")
			view = scene.find_child("DungeonView3D", true, false)
		return false
	# 端末の大きさが決まるまでゲームはコマンドを受けないので、他の確認と同じく大きさを渡し続ける
	if phase_frame % 30 == 0:
		game.set_sub_window_size(0, 100, 36)
	if Time.get_ticks_msec() > 280000:
		print("RESULT: timeout")
		OS.kill(OS.get_process_id())
	match phase:
		0:
			if not game.get_player_status().is_empty() and phase_frame > 120:
				ih.inject_key(0x1B)
				ih.inject_key(0x12)
				_next()
		1:
			if phase_frame > 60 and view.visible and view.count_instances()["boxes"] + view.count_instances()["planes"] + view.count_instances()["forms"] > 0:
				view.flush_pending_forms()
				var stats: Dictionary = view.perf_stats()
				print("PERF floor %dx%d scene=%s full_build_ms=%.1f chunks=%d form_layers=%d instances=%d" % [stats["width"], stats["height"], view.catalog.scene_name(), view.last_full_build_ms, stats["chunks"], stats["form_layer_nodes"], stats["instances"]])
				_start_pose()
				_next()
		2:
			_measure_frame()
			if frame_times.size() >= frames_per_pose:
				_report_pose()
				pose_index += 1
				if pose_index >= poses.size():
					view.set_first_person(false)
					_next()
				else:
					_start_pose()
		3:
			# 1 歩ずつ動いて、差分の反映にかかった時間を見る (壁で動けない向きがあっても、どれかで動く)
			if phase_frame % 30 == 15:
				ih.inject_key(0x1B)
			if phase_frame % 30 == 0 and phase_frame <= 120:
				if phase_frame > 30:
					_record_step()
				game.walk([6, 4, 3, 7][phase_frame / 30 - 1])
			elif phase_frame == 150:
				_record_step()
				print("PERF step update_ms max=%.2f grids=%d" % [step_max_ms, step_grids])
				print("RESULT: ", "OK" if ok else "NG")
				OS.kill(OS.get_process_id())
	return false


func _next() -> void:
	phase += 1
	phase_frame = 0


func _start_pose() -> void:
	var pose: Dictionary = poses[pose_index]
	view.set_first_person(pose["first_person"])
	if not pose["first_person"]:
		view._camera_distance = pose["distance"]
	view._camera_yaw = pose["yaw"]
	view._yaw_target = pose["yaw"]
	view._update_camera()
	frame_times.clear()
	render_samples.clear()
	last_tick = 0


func _record_step() -> void:
	if view.last_update_ms > step_max_ms:
		step_max_ms = view.last_update_ms
		step_grids = view.last_changed_grids


func _measure_frame() -> void:
	var now := Time.get_ticks_usec()
	if last_tick != 0:
		frame_times.append((now - last_tick) / 1000.0)
	last_tick = now
	# 3D の地図ビューの SubViewport の数だけを見る (全体の数には端末などの 2D の描画も入る)
	var rid: RID = view._viewport.get_viewport_rid()
	var visible_type := RenderingServer.VIEWPORT_RENDER_INFO_TYPE_VISIBLE
	var shadow_type := RenderingServer.VIEWPORT_RENDER_INFO_TYPE_SHADOW
	render_samples.append([
		RenderingServer.viewport_get_render_info(rid, visible_type, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME),
		RenderingServer.viewport_get_render_info(rid, visible_type, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME),
		RenderingServer.viewport_get_render_info(rid, visible_type, RenderingServer.VIEWPORT_RENDER_INFO_PRIMITIVES_IN_FRAME),
		RenderingServer.viewport_get_render_info(rid, shadow_type, RenderingServer.VIEWPORT_RENDER_INFO_DRAW_CALLS_IN_FRAME),
		RenderingServer.viewport_get_render_info(rid, shadow_type, RenderingServer.VIEWPORT_RENDER_INFO_OBJECTS_IN_FRAME),
	])


func _report_pose() -> void:
	var pose: Dictionary = poses[pose_index]
	var sorted := frame_times.duplicate()
	sorted.sort()
	var avg := 0.0
	for t in sorted:
		avg += t
	avg /= maxf(1.0, sorted.size())
	var p95: float = sorted[mini(sorted.size() - 1, int(sorted.size() * 0.95))] if not sorted.is_empty() else 0.0
	var last: Array = render_samples[render_samples.size() - 1] if not render_samples.is_empty() else [0, 0, 0, 0, 0]
	var stats: Dictionary = view.perf_stats()
	print("PERF pose=%s chunks=%d in_frustum=%d instances_in_frustum=%d shadow_casters=%d frame_ms avg=%.2f p95=%.2f draw_calls=%d objects=%d primitives=%d shadow_draw_calls=%d shadow_objects=%d" % [
		pose["name"], stats["chunks"], stats["chunks_in_frustum"], stats["instances_in_frustum"], stats["shadow_casters"], avg, p95, last[0], last[1], last[2], last[3], last[4]])
	check("chunks in the frustum never exceed the total (%s)" % pose["name"], stats["chunks_in_frustum"] <= stats["chunks"])
	if budget_ms > 0.0:
		check("frame time p95 within %.1f ms (%s)" % [budget_ms, pose["name"]], p95 <= budget_ms, "p95=%.2f" % p95)
