## 3D の地図ビューの地形の材質 (#10051 段階 4)
##
## 見た目の定義の "texture" / "ground_texture" に書く名前は材質の名前で、次の順で探す:
##   1. assets/textures/terrain/<名前>/albedo.(png|webp|jpg) … PBR の組 (CC0 の素材)。同じフォルダの
##      normal / roughness / ao があれば使う。法線は OpenGL の向き (緑が上)
##   2. assets/textures/terrain/<名前>.png … tools/godot/gen-terrain-textures.py が作る明暗の模様
##   3. visuals.jsonc の materials[名前].fallback に書いた別の材質 (1 からやり直す)
## どれも無ければ無地 (層 0) で描く。
##
## 3 枚の Texture2DArray を同じ層の並びで作る:
##   albedo … 色 (sRGB)
##   normal … 法線 (接空間、RGB = xyz × 0.5 + 0.5)。ファイルが無ければアルベドの明暗を高さとみなして作る
##   orm    … R = 遮蔽 (AO)、G = 粗さ。G は壁の作りの粗さ (roughness_value) と小さい方を使うので、
##            粗さのファイルが無い材質は 1 (= 壁の作りの粗さのまま)
## 色合いの掛け方 (tint) は材質ごとに 1 つ持つ。1 なら端末の地形の色をそのまま掛け (生成テクスチャ)、
## 小さいほど素材自身の色を残す (写真の素材)。掛け方は dungeon_view_3d.gd が色を作るときに使う。
##
## materials[名前] に書ける項目 (どれも省略可):
##   "fallback": 素材が無いときに代わりに使う材質の名前
##   "tint": 色合いの掛け方 (0〜1。既定は PBR の組なら 0.35、生成テクスチャなら 1)
##   "normal_strength": 明暗から作る法線の強さ (既定は PBR の組なら 1、生成テクスチャなら 2)
##   "roughness": 粗さのファイルが無いときの粗さ (0〜1。既定 1 = 壁の作りの粗さのまま)

const TEXTURE_DIR := "res://assets/textures/terrain/"
## 層の大きさの上限。素材は 1K まで置けるが、層は全て同じ大きさにそろえるので、ここまで縮める
const MAX_LAYER_SIZE := 512
const IMAGE_EXTENSIONS: Array[String] = ["png", "webp", "jpg"]
const PBR_DEFAULT_TINT := 0.35
const GENERATED_DEFAULT_TINT := 1.0
const PBR_DEFAULT_NORMAL_STRENGTH := 1.0
const GENERATED_DEFAULT_NORMAL_STRENGTH := 2.0
const MAX_FALLBACK_DEPTH := 8


## 材質の名前の出どころを決める。
## { "kind": "pbr" / "generated" / "missing", "name": 実際に使う材質の名前, "files": { 種類: パス } }
## 種類は albedo / normal / roughness / ao (pbr)、albedo (generated)
static func resolve_source(name: String, materials: Dictionary, dir: String = TEXTURE_DIR) -> Dictionary:
	var current := name
	var seen := {}
	for depth in MAX_FALLBACK_DEPTH:
		if current == "" or seen.has(current):
			break
		seen[current] = true
		var pbr_albedo := find_image_file(dir + current + "/albedo")
		if pbr_albedo != "":
			var files := { "albedo": pbr_albedo }
			for kind in ["normal", "roughness", "ao"]:
				var path := find_image_file(dir + current + "/" + kind)
				if path != "":
					files[kind] = path
			return { "kind": "pbr", "name": current, "files": files }
		if FileAccess.file_exists(dir + current + ".png"):
			return { "kind": "generated", "name": current, "files": { "albedo": dir + current + ".png" } }
		var definition: Variant = materials.get(current, {})
		current = str(definition.get("fallback", "")) if definition is Dictionary else ""
	return { "kind": "missing", "name": name, "files": {} }


## 拡張子を除いたパスに合う画像ファイル (png / webp / jpg の順)。無ければ ""
static func find_image_file(base: String) -> String:
	for extension in IMAGE_EXTENSIONS:
		if FileAccess.file_exists(base + "." + extension):
			return base + "." + extension
	return ""


## 画像を読む (インポートを通さないので、書き出し時は assets/textures を含めること)。読めなければ null
static func load_image(path: String) -> Image:
	if not FileAccess.file_exists(path):
		return null
	var bytes := FileAccess.get_file_as_bytes(path)
	var image := Image.new()
	var error := ERR_FILE_UNRECOGNIZED
	match path.get_extension().to_lower():
		"png":
			error = image.load_png_from_buffer(bytes)
		"webp":
			error = image.load_webp_from_buffer(bytes)
		"jpg", "jpeg":
			error = image.load_jpg_from_buffer(bytes)
	if error != OK:
		return null
	if image.is_compressed():
		image.decompress()
	image.convert(Image.FORMAT_RGB8)
	return image


## 明暗を高さとみなして法線の画像を作る (端は反対側とつなぐので、繰り返しても継ぎ目が出ない)
static func height_to_normal(source: Image, strength: float) -> Image:
	var width := source.get_width()
	var height := source.get_height()
	var gray := source.duplicate()
	gray.convert(Image.FORMAT_L8)
	var h: PackedByteArray = gray.get_data()
	var out := PackedByteArray()
	out.resize(width * height * 3)
	# 1 画素の高さの差 (0〜1) に掛ける量。模様の縮尺に依らないよう、画像の幅で割った値を基準にする
	var k := strength * float(width) / 128.0 / 255.0
	for y in height:
		var up := ((y - 1 + height) % height) * width
		var down := ((y + 1) % height) * width
		var row := y * width
		for x in width:
			var left := (x - 1 + width) % width
			var right := (x + 1) % width
			var dx := float(h[row + right] - h[row + left]) * k
			var dy := float(h[down + x] - h[up + x]) * k
			# 画像の上が +y (OpenGL の向き)。高さが右へ上がれば法線は左 (-x) へ、下へ上がれば上 (+y) へ傾く
			var n := Vector3(-dx, dy, 1.0).normalized()
			var o := (row + x) * 3
			out[o] = int((n.x * 0.5 + 0.5) * 255.0)
			out[o + 1] = int((n.y * 0.5 + 0.5) * 255.0)
			out[o + 2] = int((n.z * 0.5 + 0.5) * 255.0)
	return Image.create_from_data(width, height, false, Image.FORMAT_RGB8, out)


## 遮蔽と粗さから ORM の画像を作る (どちらも無ければ一色)
static func make_orm(size: int, ao: Image, roughness: Image, roughness_value: float) -> Image:
	var g := int(clampf(roughness_value, 0.0, 1.0) * 255.0)
	if ao == null and roughness == null:
		var flat := Image.create(size, size, false, Image.FORMAT_RGB8)
		flat.fill(Color8(255, g, 0))
		return flat
	var ao_data := PackedByteArray()
	var rough_data := PackedByteArray()
	if ao != null:
		var a := ao.duplicate()
		a.convert(Image.FORMAT_L8)
		ao_data = a.get_data()
	if roughness != null:
		var r := roughness.duplicate()
		r.convert(Image.FORMAT_L8)
		rough_data = r.get_data()
	var out := PackedByteArray()
	out.resize(size * size * 3)
	for i in size * size:
		out[i * 3] = ao_data[i] if not ao_data.is_empty() else 255
		out[i * 3 + 1] = rough_data[i] if not rough_data.is_empty() else g
		out[i * 3 + 2] = 0
	return Image.create_from_data(size, size, false, Image.FORMAT_RGB8, out)


## 材質の名前の並びから層を作る。
## { "layers": { 名前: 層の番号 }, "albedo" / "normal" / "orm": Array[Image] (層 0 は無地),
##   "tints": PackedFloat32Array (層ごとの色合いの掛け方), "sources": { 名前: resolve_source の結果 }, "size": 層の大きさ }
## 層の大きさは使う素材の中で一番大きいもの (MAX_LAYER_SIZE まで) にそろえる
static func build(names: Array[String], materials: Dictionary, dir: String = TEXTURE_DIR) -> Dictionary:
	var sources := {}
	var loaded := []
	var size := 1
	for name in names:
		var source := resolve_source(name, materials, dir)
		sources[name] = source
		if source["kind"] == "missing":
			push_warning("terrain material not found: " + name)
			continue
		var files: Dictionary = source["files"]
		var albedo := load_image(files["albedo"])
		if albedo == null:
			push_warning("terrain texture not usable: " + str(files["albedo"]))
			source["kind"] = "missing"
			continue
		size = maxi(size, mini(maxi(albedo.get_width(), albedo.get_height()), MAX_LAYER_SIZE))
		loaded.append([name, source, albedo])
	var albedo_layers: Array[Image] = []
	var normal_layers: Array[Image] = []
	var orm_layers: Array[Image] = []
	var tints := PackedFloat32Array([1.0])
	var layers := {}
	var white := Image.create(size, size, false, Image.FORMAT_RGB8)
	white.fill(Color.WHITE)
	var flat_normal := Image.create(size, size, false, Image.FORMAT_RGB8)
	flat_normal.fill(Color8(128, 128, 255))
	albedo_layers.append(white)
	normal_layers.append(flat_normal)
	orm_layers.append(make_orm(size, null, null, 1.0))
	for entry: Array in loaded:
		var name: String = entry[0]
		var source: Dictionary = entry[1]
		var albedo: Image = entry[2]
		var definition: Variant = materials.get(source["name"], {})
		if not (definition is Dictionary):
			definition = {}
		var pbr: bool = source["kind"] == "pbr"
		var files: Dictionary = source["files"]
		albedo = _fit(albedo, size)
		var normal: Image = null
		if files.has("normal"):
			normal = load_image(files["normal"])
		if normal != null:
			normal = _fit(normal, size)
		else:
			var strength := float(definition.get("normal_strength", PBR_DEFAULT_NORMAL_STRENGTH if pbr else GENERATED_DEFAULT_NORMAL_STRENGTH))
			normal = height_to_normal(albedo, strength)
		var ao: Image = load_image(files["ao"]) if files.has("ao") else null
		var roughness: Image = load_image(files["roughness"]) if files.has("roughness") else null
		if ao != null:
			ao = _fit(ao, size)
		if roughness != null:
			roughness = _fit(roughness, size)
		layers[name] = albedo_layers.size()
		albedo_layers.append(albedo)
		normal_layers.append(normal)
		orm_layers.append(make_orm(size, ao, roughness, float(definition.get("roughness", 1.0))))
		tints.append(clampf(float(definition.get("tint", PBR_DEFAULT_TINT if pbr else GENERATED_DEFAULT_TINT)), 0.0, 1.0))
	for list: Array[Image] in [albedo_layers, normal_layers, orm_layers]:
		for image in list:
			image.generate_mipmaps()
	return { "layers": layers, "albedo": albedo_layers, "normal": normal_layers, "orm": orm_layers,
			"tints": tints, "sources": sources, "size": size }


## 層の大きさ (正方形) にそろえる
static func _fit(image: Image, size: int) -> Image:
	if image.get_width() != size or image.get_height() != size:
		image.resize(size, size, Image.INTERPOLATE_LANCZOS)
	return image


## 色合いの掛け方で、端末の地形の色を素材の色に寄せる (1 ならそのまま、0 なら白)
static func tint_color(color: Color, tint: float) -> Color:
	var result := Color.WHITE.lerp(color, clampf(tint, 0.0, 1.0))
	result.a = color.a
	return result
