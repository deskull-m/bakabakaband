extends RefCounted

## 地形の形 (#10051 段階 3): 手続きで作るローポリのメッシュと、1 グリッドへの置き方
##
## - visuals.jsonc の "form" で選ぶ。形ごとの項目は下の各関数を参照
##   wall (壁) / liquid (液体) / tree (木) / grass (草むら) / flower (花) / thorn (いばら) /
##   door (扉) / stairs (階段) / entrance (店の入口) / rubble (瓦礫)
## - place() は 1 グリッドに置く部品を [メッシュのキー, 変換, 色の役割] の配列で返す。
##   色の役割: "main" (地形の色) / "ground" (足元の床の色) / "dark" / "trunk" / "frame" / "accent"
## - 見た目の変化 (向き・大きさ・候補) は座標のハッシュ (ctx.hash) で決め、ゲームの乱数は使わない。
##   メッシュの候補を作る乱数も種を固定した RandomNumberGenerator で、毎回同じ形になる
## - 座標は X 軸 = 東、Z 軸 = 南、1 グリッド = 1、原点はグリッドの中心の床の高さ (dungeon_view_3d.gd と同じ)

## 隣のグリッドの向きのビット (北 = y - 1)
const NORTH := 1
const EAST := 2
const SOUTH := 4
const WEST := 8
const DIRECTIONS := [[NORTH, Vector2i(0, -1)], [EAST, Vector2i(1, 0)], [SOUTH, Vector2i(0, 1)], [WEST, Vector2i(-1, 0)]]

## 壁の作り (style)。chamfer = 外に出た角を落とす幅、taper = 上へ向かって細らせる量、
## jitter = 頂点を座標のノイズでずらす量 (シェーダー)、roughness = 粗さ、alpha = 不透明度 (1 未満で半透明)
const WALL_STYLES := {
	"rock": { "chamfer": 0.28, "taper": 0.07, "jitter": 0.09, "roughness": 0.95, "alpha": 1.0 },
	"masonry": { "chamfer": 0.06, "taper": 0.0, "jitter": 0.0, "roughness": 0.85, "alpha": 1.0 },
	"brick": { "chamfer": 0.04, "taper": 0.0, "jitter": 0.0, "roughness": 0.85, "alpha": 1.0 },
	"wood": { "chamfer": 0.03, "taper": 0.0, "jitter": 0.0, "roughness": 0.75, "alpha": 1.0 },
	"glass": { "chamfer": 0.08, "taper": 0.0, "jitter": 0.0, "roughness": 0.05, "alpha": 0.45 },
	"ice": { "chamfer": 0.2, "taper": 0.05, "jitter": 0.04, "roughness": 0.12, "alpha": 1.0 },
}
## 壁が隣と見なす形 (オートタイルで「つながる」相手)
const SOLID_FORMS := ["wall"]
## メッシュの候補の数 (草・木・瓦礫)
const VARIANT_COUNT := 3

## 役割ごとの既定の色 (定義の "<役割>_color" で変えられる)
const ROLE_COLORS := {
	"trunk": Color(0.42, 0.29, 0.18),
	"frame": Color(0.36, 0.32, 0.28),
	"dark": Color(0.03, 0.03, 0.04),
	"accent": Color(0.55, 0.12, 0.1),
	"ground_plant": Color(0.24, 0.42, 0.18),
}

static var _meshes := {}


## 壁の作り (定義の "style"。"auto" はダンジョンが人工物なら masonry、それ以外は rock)
static func wall_style(params: Dictionary, artificial: bool) -> Dictionary:
	var name := str(params.get("style", "auto"))
	if name == "auto" or not WALL_STYLES.has(name):
		name = "masonry" if artificial else "rock"
	var style: Dictionary = WALL_STYLES[name].duplicate()
	style["name"] = name
	var material: Variant = params.get("material", {})
	if material is Dictionary:
		if material.has("roughness"):
			style["roughness"] = float(material["roughness"])
		if material.has("transparency"):
			style["alpha"] = 1.0 - float(material["transparency"])
		if material.has("jitter"):
			style["jitter"] = float(material["jitter"])
	return style


## 1 グリッドに置く部品。ctx は
##   pos (Vector2i) / hash (int, 座標とダンジョン ID のハッシュ) / exposed (外に面した向きのビット) /
##   solid (隣が壁の向きのビット) / open (隣が通れる向きのビット) / height (定義の高さ) / artificial (bool) /
##   style (壁の作りの名前。無ければ params と artificial から決める)
## 戻り値は部品の配列。部品は [メッシュのキー, Transform3D, 色の役割]
static func place(form: String, params: Dictionary, ctx: Dictionary) -> Array:
	var center := Vector3(ctx["pos"].x + 0.5, 0.0, ctx["pos"].y + 0.5)
	var h: int = ctx.get("hash", 0)
	match form:
		"wall":
			return _place_wall(params, ctx, center, h)
		"liquid":
			var sink := float(params.get("sink", 0.0))
			return [["liquid_plane", Transform3D(Basis(), center - Vector3(0, sink, 0)), "main"]]
		"tree":
			return _place_tree(params, center, h)
		"grass", "flower", "thorn":
			return _place_tufts(form, params, center, h)
		"door":
			return _place_door(params, ctx, center, h)
		"stairs":
			return _place_stairs(params, ctx, center)
		"entrance":
			var yaw := _facing_yaw(int(ctx.get("open", 0)))
			var basis := Basis(Vector3.UP, yaw)
			return [
				["entrance_frame", Transform3D(basis, center), "frame"],
				["entrance_doorway", Transform3D(basis, center), "dark"],
				["entrance_awning", Transform3D(basis, center), "main"],
			]
		"rubble":
			var small := str(params.get("size", "")) == "small"
			var key := "rubble_%s%d" % ["small_" if small else "", h % VARIANT_COUNT]
			return [[key, Transform3D(_yaw_basis(h).scaled(Vector3.ONE * _size_jitter(h)), center), "main"]]
	return []


## 足元に床の板を敷く形か (壁・液体・下り階段は敷かない)
static func has_ground(form: String, params: Dictionary) -> bool:
	if form == "wall" or form == "liquid":
		return false
	if form == "stairs" and str(params.get("direction", "up")) == "down":
		return false
	return true


static func _place_wall(params: Dictionary, ctx: Dictionary, center: Vector3, h: int) -> Array:
	# 呼び出し側が作りを決めてあれば (ctx.style) それを使う
	var style_name := str(ctx.get("style", ""))
	if style_name == "":
		style_name = wall_style(params, bool(ctx.get("artificial", false)))["name"]
	var height := float(ctx.get("height", 1.0))
	var height_jitter := float(params.get("height_jitter", 0.12 if style_name == "rock" else 0.0))
	height *= 1.0 + (float(h % 1000) / 1000.0 - 0.5) * height_jitter
	var key := "wall_%s_%d" % [style_name, int(ctx.get("exposed", 0))]
	return [[key, Transform3D(Basis().scaled(Vector3(1, height, 1)), center), "main"]]


static func _place_tree(params: Dictionary, center: Vector3, h: int) -> Array:
	var size := float(params.get("size", 1.0)) * _size_jitter(h)
	var basis := _yaw_basis(h).scaled(Vector3.ONE * size)
	var canopy := str(params.get("canopy", "auto"))
	if canopy == "auto":
		canopy = "conifer" if (h / 7) % 3 == 0 else "round"
	var canopy_key := "canopy_conifer" if canopy == "conifer" else "canopy_round_%d" % (h % VARIANT_COUNT)
	return [["tree_trunk", Transform3D(basis, center), "trunk"], [canopy_key, Transform3D(basis, center), "main"]]


static func _place_tufts(form: String, params: Dictionary, center: Vector3, h: int) -> Array:
	# 草むらは疎らに置く (density = 草を置くグリッドの割合)
	var density := float(params.get("density", 1.0))
	if float((h / 13) % 100) / 100.0 >= density:
		return []
	var variant := h % VARIANT_COUNT
	var xform := Transform3D(_yaw_basis(h).scaled(Vector3.ONE * _size_jitter(h)), center)
	if form == "flower":
		return [["flower_stems_%d" % variant, xform, "ground_plant"], ["flower_heads_%d" % variant, xform, "main"]]
	return [["%s_%d" % [form, variant], xform, "main"]]


## 扉: 枠と扉板。state = "closed" / "open" / "broken" (無ければ形状から決めた値)。
## 隣の壁が東西にあれば東西に渡し、それ以外は南北に渡す
static func _place_door(params: Dictionary, ctx: Dictionary, center: Vector3, h: int) -> Array:
	var solid: int = ctx.get("solid", 0)
	var across_x := (solid & (EAST | WEST)) != 0 or (solid & (NORTH | SOUTH)) == 0
	var basis := Basis() if across_x else Basis(Vector3.UP, PI / 2)
	var frame := Transform3D(basis, center)
	var state := str(params.get("state", "closed"))
	var parts: Array = [["door_frame", frame, "frame"]]
	# 扉板は蝶番 (左の柱の内側) を原点に作ってある
	var hinge := frame * Vector3(-0.38, 0, 0)
	match state:
		"open":
			parts.append(["door_slab", Transform3D(basis * Basis(Vector3.UP, -PI / 2), hinge), "main"])
		"broken":
			var fallen := basis * Basis(Vector3.UP, (float(h % 40) - 20.0) * PI / 180.0) * Basis(Vector3.RIGHT, -PI / 2)
			parts.append(["door_slab", Transform3D(fallen, frame * Vector3(-0.38, 0.04, -0.45)), "main"])
		_:
			parts.append(["door_slab", Transform3D(basis, hinge), "main"])
	return parts


## 階段: direction = "up" / "down"。上りは壁を背にして上がり、下りは穴の中へ降りる
static func _place_stairs(params: Dictionary, ctx: Dictionary, center: Vector3) -> Array:
	# 段は北へ向かって上がる (下りは北へ向かって降りる) 形で作ってあるので、壁の方へ回す
	var basis := Basis(Vector3.UP, _facing_yaw(int(ctx.get("solid", 0))) + PI)
	if str(params.get("direction", "up")) == "down":
		return [
			["stairs_down_rim", Transform3D(basis, center), "ground"],
			["stairs_down_well", Transform3D(basis, center), "dark"],
			["stairs_down_steps", Transform3D(basis, center), "main"],
		]
	return [["stairs_up_steps", Transform3D(basis, center), "main"]]


## 向きのビットの中から 1 つを選び、その方を向く回転 (南を正面 = 0)。南 → 東 → 西 → 北 の順で探す
static func _facing_yaw(bits: int) -> float:
	if bits & SOUTH:
		return 0.0
	if bits & EAST:
		return PI / 2
	if bits & WEST:
		return -PI / 2
	if bits & NORTH:
		return PI
	return 0.0


static func _yaw_basis(h: int) -> Basis:
	return Basis(Vector3.UP, float((h >> 4) % 360) * PI / 180.0)


static func _size_jitter(h: int) -> float:
	return 0.85 + float((h >> 9) % 31) / 100.0


# ---- メッシュ ----

## メッシュのキーからメッシュを作る (作ったものは覚えておく)。知らないキーは null
static func get_mesh(key: String) -> Mesh:
	if _meshes.has(key):
		return _meshes[key]
	var mesh := _build_mesh(key)
	if mesh != null:
		_meshes[key] = mesh
	return mesh


static func _build_mesh(key: String) -> Mesh:
	if key.begins_with("wall_"):
		var parts := key.split("_")
		if parts.size() != 3 or not WALL_STYLES.has(parts[1]):
			return null
		var style: Dictionary = WALL_STYLES[parts[1]]
		return wall_mesh(float(style["chamfer"]), float(style["taper"]), int(parts[2]))
	var variant := int(key.get_slice("_", key.get_slice_count("_") - 1)) if key[key.length() - 1].is_valid_int() else 0
	match key.trim_suffix("_%d" % variant) if key[key.length() - 1].is_valid_int() else key:
		"liquid_plane":
			var plane := PlaneMesh.new()
			plane.size = Vector2(1, 1)
			plane.subdivide_width = 5
			plane.subdivide_depth = 5
			return plane
		"tree_trunk":
			return _prism_mesh(6, 0.075, 0.05, 0.0, 0.55)
		"canopy_round":
			return _canopy_round_mesh(variant)
		"canopy_conifer":
			return _merge([_cone_mesh(8, 0.38, 0.3, 0.85), _cone_mesh(8, 0.28, 0.62, 1.15)])
		"grass":
			return _tuft_mesh(variant, 9, 0.16, 0.3, 0.05, 0.25)
		"thorn":
			return _tuft_mesh(variant + 10, 14, 0.25, 0.45, 0.035, 0.6)
		"flower_stems":
			return _tuft_mesh(variant + 20, 6, 0.18, 0.28, 0.03, 0.15)
		"flower_heads":
			return _flower_heads_mesh(variant + 20, 6, 0.18, 0.28)
		"door_frame":
			return _door_frame_mesh(1.05)
		"door_slab":
			return _box_mesh(Vector3(0.0, 0.0, -0.035), Vector3(0.76, 0.92, 0.035))
		"stairs_up_steps":
			return _stairs_up_mesh()
		"stairs_down_rim":
			return _stairs_down_rim_mesh()
		"stairs_down_well":
			return _stairs_down_well_mesh()
		"stairs_down_steps":
			return _stairs_down_steps_mesh()
		"entrance_frame":
			return _door_frame_mesh(1.25)
		"entrance_doorway":
			return _box_mesh(Vector3(-0.38, 0.0, -0.02), Vector3(0.38, 1.13, 0.02))
		"entrance_awning":
			return _awning_mesh()
		"rubble":
			return _rubble_mesh(variant, 6, 0.11, 0.2)
		"rubble_small":
			return _rubble_mesh(variant + 10, 3, 0.07, 0.12)
	return null


## 頂点と三角形を集めて ArrayMesh にする小さな道具 (面ごとに法線を付け、角張った見た目にする)
class Builder:
	var vertices := PackedVector3Array()

	## 外から見て時計回りの三角形を足す (Godot の表面の向き)
	func tri(a: Vector3, b: Vector3, c: Vector3) -> void:
		vertices.append(a)
		vertices.append(b)
		vertices.append(c)

	## 外から見て時計回りの四角形 (a → b → c → d) を足す
	func quad(a: Vector3, b: Vector3, c: Vector3, d: Vector3) -> void:
		tri(a, b, c)
		tri(a, c, d)

	func both_sides(a: Vector3, b: Vector3, c: Vector3) -> void:
		tri(a, b, c)
		tri(a, c, b)

	func add_box(lo: Vector3, hi: Vector3) -> void:
		var p := [
			Vector3(lo.x, lo.y, lo.z), Vector3(hi.x, lo.y, lo.z), Vector3(hi.x, lo.y, hi.z), Vector3(lo.x, lo.y, hi.z),
			Vector3(lo.x, hi.y, lo.z), Vector3(hi.x, hi.y, lo.z), Vector3(hi.x, hi.y, hi.z), Vector3(lo.x, hi.y, hi.z),
		]
		quad(p[4], p[5], p[6], p[7]) # 上
		quad(p[3], p[2], p[1], p[0]) # 下
		quad(p[7], p[6], p[2], p[3]) # 南
		quad(p[5], p[4], p[0], p[1]) # 北
		quad(p[6], p[5], p[1], p[2]) # 東
		quad(p[4], p[7], p[3], p[0]) # 西

	func append(other: Builder) -> void:
		vertices.append_array(other.vertices)

	func commit() -> ArrayMesh:
		var normals := PackedVector3Array()
		normals.resize(vertices.size())
		for i in range(0, vertices.size(), 3):
			var n := (vertices[i + 2] - vertices[i]).cross(vertices[i + 1] - vertices[i]).normalized()
			normals[i] = n
			normals[i + 1] = n
			normals[i + 2] = n
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = vertices
		arrays[Mesh.ARRAY_NORMAL] = normals
		var mesh := ArrayMesh.new()
		if not vertices.is_empty():
			mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		return mesh


## 面の法線 (Builder と同じ向きの決め方。確認用)
static func face_normal(a: Vector3, b: Vector3, c: Vector3) -> Vector3:
	return (c - a).cross(b - a).normalized()


## 壁の柱: 足元の四角形の、外に面した 2 辺に挟まれた角を chamfer だけ落とし (4 辺とも外なら八角柱)、
## 外に面した辺は上へ向かって taper だけ内へ寄せる。側面は縦横に分割し、シェーダーで頂点をずらせるようにする。
## exposed は外に面した向きのビット (NORTH / EAST / SOUTH / WEST)
static func wall_mesh(chamfer: float, taper: float, exposed: int) -> ArrayMesh:
	var corners := [
		[Vector2(-0.5, -0.5), NORTH, WEST], [Vector2(0.5, -0.5), NORTH, EAST],
		[Vector2(0.5, 0.5), SOUTH, EAST], [Vector2(-0.5, 0.5), SOUTH, WEST],
	]
	# 上から見て時計回り (北西 → 北東 → 南東 → 南西) の足元の多角形
	var outline := PackedVector2Array()
	for i in corners.size():
		var corner: Array = corners[i]
		var p: Vector2 = corner[0]
		if chamfer > 0.0 and (exposed & corner[1]) and (exposed & corner[2]):
			var prev: Vector2 = corners[(i + 3) % 4][0]
			var next: Vector2 = corners[(i + 1) % 4][0]
			outline.append(p + (prev - p).normalized() * chamfer)
			outline.append(p + (next - p).normalized() * chamfer)
		else:
			outline.append(p)
	# 辺を 0.35 程度の長さに分ける
	var ring := PackedVector2Array()
	for i in outline.size():
		var a := outline[i]
		var b := outline[(i + 1) % outline.size()]
		var segments := maxi(1, ceili(a.distance_to(b) / 0.35))
		for s in segments:
			ring.append(a.lerp(b, float(s) / segments))
	var top := PackedVector2Array()
	for p in ring:
		var q := p
		if exposed & EAST and q.x > 0.0:
			q.x -= taper * q.x / 0.5
		if exposed & WEST and q.x < 0.0:
			q.x -= taper * q.x / 0.5
		if exposed & SOUTH and q.y > 0.0:
			q.y -= taper * q.y / 0.5
		if exposed & NORTH and q.y < 0.0:
			q.y -= taper * q.y / 0.5
		top.append(q)
	const LEVELS := 3
	var b := Builder.new()
	for level in LEVELS:
		var t0 := float(level) / LEVELS
		var t1 := float(level + 1) / LEVELS
		for i in ring.size():
			var j := (i + 1) % ring.size()
			var a0 := ring[i].lerp(top[i], t0)
			var b0 := ring[j].lerp(top[j], t0)
			var a1 := ring[i].lerp(top[i], t1)
			var b1 := ring[j].lerp(top[j], t1)
			b.quad(Vector3(a0.x, t0, a0.y), Vector3(b0.x, t0, b0.y), Vector3(b1.x, t1, b1.y), Vector3(a1.x, t1, a1.y))
	var middle := Vector3(0, 1, 0)
	for i in top.size():
		var j := (i + 1) % top.size()
		b.tri(middle, Vector3(top[i].x, 1, top[i].y), Vector3(top[j].x, 1, top[j].y))
	return b.commit()


static func _merge(meshes: Array) -> ArrayMesh:
	var b := Builder.new()
	for mesh: ArrayMesh in meshes:
		var arrays := mesh.surface_get_arrays(0)
		b.vertices.append_array(arrays[Mesh.ARRAY_VERTEX])
	return b.commit()


static func _box_mesh(lo: Vector3, hi: Vector3) -> ArrayMesh:
	var b := Builder.new()
	b.add_box(lo, hi)
	return b.commit()


## 角柱 (下の半径 r0・上の半径 r1、y0 から y1)
static func _prism_mesh(sides: int, r0: float, r1: float, y0: float, y1: float) -> ArrayMesh:
	var b := Builder.new()
	for i in sides:
		var a0 := float(i) / sides * TAU
		var a1 := float(i + 1) / sides * TAU
		var p0 := Vector3(cos(a0), 0, sin(a0))
		var p1 := Vector3(cos(a1), 0, sin(a1))
		b.quad(p1 * r1 + Vector3(0, y1, 0), p0 * r1 + Vector3(0, y1, 0), p0 * r0 + Vector3(0, y0, 0), p1 * r0 + Vector3(0, y0, 0))
		b.tri(Vector3(0, y1, 0), p0 * r1 + Vector3(0, y1, 0), p1 * r1 + Vector3(0, y1, 0))
	return b.commit()


static func _cone_mesh(sides: int, radius: float, y0: float, y1: float) -> ArrayMesh:
	var b := Builder.new()
	var apex := Vector3(0, y1, 0)
	for i in sides:
		var a0 := float(i) / sides * TAU
		var a1 := float(i + 1) / sides * TAU
		var p0 := Vector3(cos(a0) * radius, y0, sin(a0) * radius)
		var p1 := Vector3(cos(a1) * radius, y0, sin(a1) * radius)
		b.tri(apex, p0, p1)
		b.tri(Vector3(0, y0, 0), p1, p0)
	return b.commit()


## 正二十面体を少し崩した塊 (seed で形が決まる)
static func _blob(b: Builder, rng: RandomNumberGenerator, center: Vector3, radius: Vector3, roughness: float) -> void:
	var t := (1.0 + sqrt(5.0)) / 2.0
	var v := [
		Vector3(-1, t, 0), Vector3(1, t, 0), Vector3(-1, -t, 0), Vector3(1, -t, 0),
		Vector3(0, -1, t), Vector3(0, 1, t), Vector3(0, -1, -t), Vector3(0, 1, -t),
		Vector3(t, 0, -1), Vector3(t, 0, 1), Vector3(-t, 0, -1), Vector3(-t, 0, 1),
	]
	var faces := [
		[0, 11, 5], [0, 5, 1], [0, 1, 7], [0, 7, 10], [0, 10, 11], [1, 5, 9], [5, 11, 4], [11, 10, 2], [10, 7, 6], [7, 1, 8],
		[3, 9, 4], [3, 4, 2], [3, 2, 6], [3, 6, 8], [3, 8, 9], [4, 9, 5], [2, 4, 11], [6, 2, 10], [8, 6, 7], [9, 8, 1],
	]
	var points := []
	for p: Vector3 in v:
		var k := 1.0 + rng.randf_range(-roughness, roughness)
		points.append(center + p.normalized() * radius * k)
	for f: Array in faces:
		# 元の並びは外から見て反時計回りなので、入れ替えて時計回りにする
		b.tri(points[f[0]], points[f[2]], points[f[1]])


static func _canopy_round_mesh(variant: int) -> ArrayMesh:
	var rng := RandomNumberGenerator.new()
	rng.seed = 1000 + variant
	var b := Builder.new()
	_blob(b, rng, Vector3(0, 0.78, 0), Vector3(0.36, 0.3, 0.36), 0.12)
	for k in 2:
		var angle := rng.randf() * TAU
		var offset := Vector3(cos(angle), 0, sin(angle)) * rng.randf_range(0.14, 0.2)
		_blob(b, rng, Vector3(0, rng.randf_range(0.62, 0.95), 0) + offset, Vector3.ONE * rng.randf_range(0.18, 0.24), 0.15)
	return b.commit()


## 草の束: 細い三角形の葉を、半径 spread の中に count 本立てる (両面)
static func _tuft_mesh(seed_value: int, count: int, h0: float, h1: float, width: float, lean: float) -> ArrayMesh:
	var rng := RandomNumberGenerator.new()
	rng.seed = 2000 + seed_value
	var b := Builder.new()
	for k in count:
		var base := _tuft_point(rng)
		var angle := rng.randf() * TAU
		var side := Vector3(cos(angle), 0, sin(angle)) * width * 0.5
		var tip := base + Vector3(rng.randf_range(-lean, lean) * 0.2, rng.randf_range(h0, h1), rng.randf_range(-lean, lean) * 0.2)
		b.both_sides(base - side, tip, base + side)
	return b.commit()


static func _tuft_point(rng: RandomNumberGenerator) -> Vector3:
	var angle := rng.randf() * TAU
	var r := sqrt(rng.randf()) * 0.38
	return Vector3(cos(angle) * r, 0.0, sin(angle) * r)


## 花の頭: _tuft_mesh と同じ種で同じ茎の先に小さな八面体を置く
static func _flower_heads_mesh(seed_value: int, count: int, h0: float, h1: float) -> ArrayMesh:
	var rng := RandomNumberGenerator.new()
	rng.seed = 2000 + seed_value
	var b := Builder.new()
	for k in count:
		var base := _tuft_point(rng)
		rng.randf() # 葉の向き (_tuft_mesh と乱数の並びを揃える)
		var tip := base + Vector3(rng.randf_range(-0.15, 0.15) * 0.2, rng.randf_range(h0, h1), rng.randf_range(-0.15, 0.15) * 0.2)
		var r := 0.04
		var top := tip + Vector3(0, r, 0)
		var bottom := tip - Vector3(0, r * 0.6, 0)
		var ring := [tip + Vector3(r, 0, 0), tip + Vector3(0, 0, r), tip + Vector3(-r, 0, 0), tip + Vector3(0, 0, -r)]
		for i in 4:
			var p0: Vector3 = ring[i]
			var p1: Vector3 = ring[(i + 1) % 4]
			b.tri(top, p0, p1)
			b.tri(bottom, p1, p0)
	return b.commit()


## 扉・入口の枠: 左右の柱と上の梁 (東西に渡す向き)
static func _door_frame_mesh(height: float) -> ArrayMesh:
	var b := Builder.new()
	b.add_box(Vector3(-0.5, 0, -0.11), Vector3(-0.38, height, 0.11))
	b.add_box(Vector3(0.38, 0, -0.11), Vector3(0.5, height, 0.11))
	b.add_box(Vector3(-0.38, height - 0.12, -0.11), Vector3(0.38, height, 0.11))
	return b.commit()


## 上り階段: 南の端から北へ 4 段上がる
static func _stairs_up_mesh() -> ArrayMesh:
	var b := Builder.new()
	for k in 4:
		b.add_box(Vector3(-0.4, 0, 0.5 - 0.25 * (k + 1)), Vector3(0.4, 0.2 * (k + 1), 0.5 - 0.25 * k))
	return b.commit()


const WELL_HALF := 0.4
const WELL_DEPTH := 0.8


## 下り階段の穴の縁 (グリッドの四角から穴を除いた床)
static func _stairs_down_rim_mesh() -> ArrayMesh:
	var b := Builder.new()
	var o := 0.5
	var i := WELL_HALF
	b.quad(Vector3(-o, 0, -o), Vector3(o, 0, -o), Vector3(o, 0, -i), Vector3(-o, 0, -i))
	b.quad(Vector3(-o, 0, i), Vector3(o, 0, i), Vector3(o, 0, o), Vector3(-o, 0, o))
	b.quad(Vector3(-o, 0, -i), Vector3(-i, 0, -i), Vector3(-i, 0, i), Vector3(-o, 0, i))
	b.quad(Vector3(i, 0, -i), Vector3(o, 0, -i), Vector3(o, 0, i), Vector3(i, 0, i))
	return b.commit()


## 下り階段の穴の内壁と底 (内側を向く)
static func _stairs_down_well_mesh() -> ArrayMesh:
	var b := Builder.new()
	var i := WELL_HALF
	var d := -WELL_DEPTH
	b.quad(Vector3(-i, 0, -i), Vector3(i, 0, -i), Vector3(i, d, -i), Vector3(-i, d, -i))
	b.quad(Vector3(i, 0, i), Vector3(-i, 0, i), Vector3(-i, d, i), Vector3(i, d, i))
	b.quad(Vector3(-i, 0, i), Vector3(-i, 0, -i), Vector3(-i, d, -i), Vector3(-i, d, i))
	b.quad(Vector3(i, 0, -i), Vector3(i, 0, i), Vector3(i, d, i), Vector3(i, d, -i))
	b.quad(Vector3(-i, d, -i), Vector3(i, d, -i), Vector3(i, d, i), Vector3(-i, d, i))
	return b.commit()


## 下り階段の段: 穴の南の縁から北へ 4 段降りる
static func _stairs_down_steps_mesh() -> ArrayMesh:
	var b := Builder.new()
	var step := WELL_HALF * 2.0 / 4.0
	for k in 4:
		var z0 := WELL_HALF - step * (k + 1)
		var z1 := WELL_HALF - step * k
		b.add_box(Vector3(-WELL_HALF + 0.02, -WELL_DEPTH, z0), Vector3(WELL_HALF - 0.02, -0.18 * (k + 1), z1))
	return b.commit()


## 店の入口の日除け: 枠の上から南 (正面) へ下がる板
static func _awning_mesh() -> ArrayMesh:
	var b := Builder.new()
	var y0 := 1.22
	var y1 := 0.98
	var z1 := 0.42
	var back_l := Vector3(-0.5, y0, 0.1)
	var back_r := Vector3(0.5, y0, 0.1)
	var front_l := Vector3(-0.5, y1, z1)
	var front_r := Vector3(0.5, y1, z1)
	b.quad(back_l, back_r, front_r, front_l)
	b.quad(back_r, back_l, front_l, front_r)
	return b.commit()


## 瓦礫の山: 崩した塊を count 個積む
static func _rubble_mesh(seed_value: int, count: int, r0: float, r1: float) -> ArrayMesh:
	var rng := RandomNumberGenerator.new()
	rng.seed = 3000 + seed_value
	var b := Builder.new()
	for k in count:
		var r := rng.randf_range(r0, r1)
		var p := _tuft_point(rng) * 0.9
		var y := r * 0.6 + (0.12 if k >= count - 1 and count > 3 else 0.0)
		_blob(b, rng, Vector3(p.x, y, p.z), Vector3(r, r * 0.75, r), 0.25)
	return b.commit()
