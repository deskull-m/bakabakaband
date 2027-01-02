extends SubViewportContainer

## 3D の地図ビュー (最小構成、#9298)
##
## ワールドスナップショット (#9292/#9293) を受け、地形を MultiMesh、クリーチャー・プレイヤーを立てた
## 立体の文字、床アイテムを床に寝かせた立体の文字で描く。見た目は visual_catalog.gd (#9297) で決める。
## 地図を見ている間だけ view_switcher.gd (#9294) が見せる。
##
## - 地形はグリッドごとに MultiMesh のインスタンスを 1 つ割り当てる (箱用と板用の 2 つ)。
##   差分では変わったグリッドのインスタンスだけを書き換える
## - MultiMesh は地図を CHUNK_SIZE 四方の範囲に分けて持つ (#10051 段階 6)。範囲ごとに AABB を決めておくので、
##   カメラに入らない範囲は描かれない。範囲の節は範囲の中心に置き、インスタンスの位置は中心からの相対にする
## - 形 (#10051 段階 3、terrain_forms.gd) で描く地形は、足元の床を板用の MultiMesh に、形の部品を
##   メッシュと材質の組ごとの MultiMesh (FormLayer) に置く。壁のつながり・扉の向き・床の境目は隣の
##   グリッドで決まるので、差分では変わったグリッドの隣も描き直す。光る地形 (溶岩など) にはプレイヤーに
##   近いものから光を置く。タイル表示中は形を使わず、定義の shape の箱・板で描く
## - 座標は X 軸 = 東、Z 軸 = 南、1 グリッド = 1 (input_intents.gd と同じ)
## - 左クリックでトラベル、右クリックでターゲット (#9296)。中ボタンのドラッグでカメラを回し、
##   Shift + ホイールで寄る・引く
## - ターゲットの選択・場所の指定 (画面の状態が TARGETING) の間は、カーソルのマスに照準の輪を置き、
##   ターゲットの選択ではプレイヤーからの射線 (ゲーム側の observe_target_path()) をマスごとの印で描く。
##   カメラはプレイヤーとカーソルの中間を見る
## - クリーチャーとプレイヤーは文字を押し出した立体 (TextMesh) で立て、平行光で床に影を落とす。
##   足元にはグラデーションの円を敷き、どのグリッドにいるかを示す。文字はカメラの向きに合わせて回す
## - 視界・光源・記憶 (#9299): グリッドは「視界内で明るい」「視界内だが暗い」「記憶だけ」の 3 段階の
##   明るさで描き、未知のグリッドは描かない。盲目なら全て記憶だけとして描く。プレイヤーの光源と
##   光を持つモンスターには OmniLight3D を置く。見え方の判定はすべてゲーム側の値 (スナップショット)
##   に従い、3D の光の届き方で見えるかどうかを決めることはしない
## - FPS モード (#8805、下のバーの「FPS」ボタン・Ctrl+Shift+F): カメラをプレイヤーの目の高さに置き、
##   向いている方を見る一人称の視点にする。向きは 8 方向 (45 度) 単位で、←→ キーで回る。
##   ↑↓ とテンキーは向きに合わせてゲームの方向に直して送る (main.gd が first_person_direction() で変換する)。
##   ターゲットの選択・場所の指定の間はカーソルが見えるよう、いつもの見下ろしの視点に戻す
## - Original32 (32×32) のタイル表示中は、スナップショットのタイルの番号 (tiles / tile / player_tile) を使い、
##   地形の箱・板にタイルを貼り、クリーチャーとプレイヤーはタイルの立像 (切り抜いた板)、床アイテムは
##   床に寝かせたタイルで描く。タイルの無い記号 (文字で描く記号) は従来どおり立体の文字で描く

const VisualCatalog = preload("res://scripts/visual_catalog.gd")
const TerrainShader = preload("res://shaders/terrain.gdshader")
const TerrainGlassShader = preload("res://shaders/terrain_glass.gdshader")
const TerrainLiquidShader = preload("res://shaders/terrain_liquid.gdshader")
const TerrainForms = preload("res://scripts/terrain_forms.gd")
const TerrainMaterials = preload("res://scripts/terrain_materials.gd")
const Atmosphere = preload("res://scripts/atmosphere.gd")
const TileStandeeShader = preload("res://shaders/tile_standee.gdshader")
const InputIntents = preload("res://scripts/input_intents.gd")

## ObservedGridFlag / ObservedCreatureFlag
const GRID_KNOWN := 1 << 0
const GRID_IN_VIEW := 1 << 1
const GRID_LIT := 1 << 2
const GRID_OBJECT := 1 << 3
const CREATURE_IN_VIEW := 1 << 0

## 置かないインスタンスの変換 (大きさ 0)
var HIDDEN := Transform3D(Basis().scaled(Vector3.ZERO), Vector3.ZERO)
## MultiMesh を分ける範囲の一辺のグリッド数 (ダンジョンは最大 132 四方 = 9×9 範囲、街・荒野は 242 四方 = 16×16 範囲)
const CHUNK_SIZE := 16
## 範囲の AABB の高さと、はみ出す分の余白 (木の樹冠・液体の沈み・回した部品が範囲の外へ出ても欠けないように)
const CHUNK_Y_LOW := -2.0
const CHUNK_Y_HIGH := 6.0
const CHUNK_MARGIN := 1.0
## 草・花・茨・小さな瓦礫は、カメラからこの距離より遠い範囲では描かない (遠いマスの LOD)
const DETAIL_LOD_DISTANCE := 42.0
const DETAIL_LOD_MARGIN := 4.0
const DETAIL_MESHES := ["grass", "thorn", "flower_stems", "flower_heads", "rubble_small"]
## 影を落とすクリーチャーはプレイヤーから この距離 (グリッド、チェビシェフ距離) 以内で視界内のものだけ
const SHADOW_CASTER_RADIUS := 12
## 平行光の影を描く距離: 見下ろしはカメラの距離に比例させ、FPS は近くだけ
const SHADOW_DISTANCE_PER_CAMERA_DISTANCE := 1.4
const SHADOW_DISTANCE_BASE := 6.0
const FIRST_PERSON_SHADOW_DISTANCE := 24.0
## カメラの描く距離 (奥の面)。FPS は地平線まで見えると街・荒野で範囲を大量に描くので、ここまでにする
const FIRST_PERSON_FAR := 60.0
const OVERHEAD_FAR_PER_CAMERA_DISTANCE := 4.0
const OVERHEAD_FAR_MIN := 100.0
const MOVE_TWEEN_SEC := 0.12

var game: Node = null
var catalog := VisualCatalog.new()

var _viewport: SubViewport
var _world: Node3D
var _camera: Camera3D
var _box_mesh: Mesh
var _plane_mesh: Mesh
var _box_chunks: Array[MultiMesh] = [] ## 範囲ごとの箱の MultiMesh (範囲の中のグリッドごとに 1 インスタンス)
var _plane_chunks: Array[MultiMesh] = [] ## 範囲ごとの板の MultiMesh
var _chunk_nodes: Array[Node] = [] ## 箱・板の範囲の節 (地図の大きさが変わったら作り直す)
var _chunk_origins := PackedVector3Array() ## 範囲ごとの節の位置 (範囲の中心)
var _chunks_x := 0
var _chunks_y := 0
var _creature_root: Node3D
var _item_root: Node3D
var _player_token: Node3D

var _version := 0
var _width := 0
var _height := 0
var _terrain := PackedInt32Array()
var _flags := PackedByteArray()
var _tvals := PackedByteArray()
var _object_symbols := PackedByteArray() ## グリッドごとに床アイテム自身の色・文字の 2 バイト (無ければ 0)
var _symbols := PackedByteArray()
## グリッドごとに置いたもの (KIND_*)
var _grid_kind := PackedByteArray()
const KIND_NONE := 0
const KIND_BOX := 1
const KIND_PLANE := 2
## 箱も板も置かず、端末の文字のビルボードだけを立てる (定義が無い地形)
const KIND_GLYPH := 3
## 形 (#10051 段階 3、terrain_forms.gd) で描く。足元の床の板は板用の MultiMesh、形の部品はメッシュごとの層に置く
const KIND_FORM := 4
var _terrain_labels := {} ## グリッドの添字 → Label3D (文字で描く地形・文字を重ねる地形)
var _creature_tokens := {} ## id → Node3D (立体の文字と足元の円、_make_token)
var _creature_tweens := {} ## id → Tween (隣へ動く途中のもの)
var _item_labels := {} ## グリッドの添字 → Node3D (床に寝かせた立体の文字、_make_item_token)
var _player := Vector2i.ZERO
var _camera_yaw := 0.0
var _camera_distance := 22.0

## 床の板は端末の色そのままだと明るすぎて上のビルボードが見づらいので落とす
const PLANE_BRIGHTNESS := 0.35
## テクスチャを貼った板の明るさ (テクスチャ自体が暗い分を戻す)
const TEXTURED_PLANE_BRIGHTNESS := 0.6
## 視界内だが暗いグリッドの明るさ
const UNLIT_BRIGHTNESS := 0.55
## 記憶だけのグリッドの明るさと彩度
const MEMORY_BRIGHTNESS := 0.3
const MEMORY_SATURATION := 0.25
## 光を持つモンスターに置く光の上限 (多すぎると重い)
const MAX_CREATURE_LIGHTS := 16

var _blind := false
var _player_light: OmniLight3D
var _creature_lights := {} ## id → OmniLight3D
var _dragging := false

## テクスチャの名前 → Texture2DArray の層 (0 は無地)
var _texture_layers := {}
var _terrain_material: ShaderMaterial
var _floor_material: ShaderMaterial ## 床の板 (凹凸と境目のなじませ方を付ける)
var _form_materials := {} ## 材質のキー → ShaderMaterial (壁の作りごと・液体・その他の形)
var _form_layers := {} ## 層の登録名 (メッシュのキー | 材質のキー @ 範囲、layer_id()) → FormLayer
var _grid_parts := [] ## グリッドごとに、形の部品を置いている層のキーの配列
var _dungeon_id := 0
var _artificial := false ## いまのフロアが人工物か (壁の作り "auto" を決める)
var _form_ctx := {} ## terrain_forms.place() に渡す ctx (グリッドごとに作り直さず使い回す)
var _solid_lut := PackedByteArray() ## 地形 ID → 0 = 未解決 / 1 = 壁としてつながらない / 2 = つながる
## 全体を作り直すときは、プレイヤーから FORM_SYNC_RADIUS グリッドの内だけを形で描き、外は箱・板で描いておく。
## 外のグリッドはプレイヤーに近い順に、フレームごとに FORM_UPGRADE_BUDGET_USEC まで形に描き直す
## (街・荒野の 242×242 を一度に形で作ると 1 秒を超えて止まるため)
const FORM_SYNC_RADIUS := 20
const FORM_UPGRADE_BUDGET_USEC := 4000
var _pending_forms := PackedInt32Array() ## 形に描き直すグリッドの添字 (プレイヤーに近い順)
var _pending_pos := 0
var _form_ready := PackedByteArray() ## グリッドごとに 1 なら形で描き終えている (形の無い地形も 1)
var _glow_grids := {} ## 光る地形 (定義の light) で視界内のグリッドの添字 → light の定義
var _glow_lights: Array[OmniLight3D] = []
## 光る地形に置く光の数の上限 (プレイヤーに近い順に選ぶ)
const MAX_GLOW_LIGHTS := 12
## 光る地形の光どうしを離す距離 (グリッド)
const GLOW_LIGHT_SPACING := 2.5
## 役割ごとの色に掛ける明るさ (足元の床は板と同じく暗めにする)
const FORM_BRIGHTNESS := 0.85

## Original32 のタイル (#9626 の 2D 表示と同じ画像)。_use_tiles が真の間だけ使う
var _use_tiles := false
var _tiles := PackedInt32Array() ## グリッドごとに背景 (地形)・床アイテムのタイルの番号 (無ければ -1) の 2 つ
var _tile_material: ShaderMaterial ## 立像・床アイテムのタイルの板が共有する材質
## タイルを貼った地形の色 (タイル自体が端末と同じ明るさの段階を持つので、段階を重ねて暗くしない)
const TILE_TERRAIN_COLOR := Color(1, 1, 1)
## 立像の大きさ (グリッド = 1.0、クリーチャーの見た目の大きさを掛ける) と、床アイテムのタイルの大きさ
const STANDEE_SIZE := 0.95
const ITEM_TILE_SIZE := 0.7
## 感知しただけで直接見えていないクリーチャーの立像の明るさ
const UNSEEN_STANDEE_TINT := Color(0.6, 0.6, 0.6)

## ダンジョンの雰囲気 (#10051 の段階 5、atmosphere.gd)
var _environment: Environment
var _sun: DirectionalLight3D
var _atmosphere := {}
var _atmosphere_key := [] ## [場面, 昼か] (変わったときだけ当て直す)
var _particles: CPUParticles3D = null
var _particles_name := ""
var _particles_enabled := true

## 計測 (ミリ秒)
var last_full_build_ms := 0.0
var last_update_ms := 0.0
var last_changed_grids := 0


func _ready() -> void:
	stretch = true
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP
	_viewport = SubViewport.new()
	_viewport.own_world_3d = true
	_viewport.handle_input_locally = false
	add_child(_viewport)
	_world = Node3D.new()
	_viewport.add_child(_world)

	var env := WorldEnvironment.new()
	env.environment = Environment.new()
	env.environment.background_mode = Environment.BG_COLOR
	env.environment.background_color = Color.BLACK
	env.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.environment.ambient_light_color = Color(AMBIENT_LEVEL, AMBIENT_LEVEL, AMBIENT_LEVEL)
	_world.add_child(env)
	_environment = env.environment
	# 箱の面を見分けるための弱い平行光。明るさの段階はグリッドの色で表し、光源は OmniLight3D で添える
	# クリーチャーの立体の文字の影を床に落とす (地形は影を落とさない。_make_chunk_multimesh)
	var sun := DirectionalLight3D.new()
	sun.light_energy = SUN_ENERGY
	sun.rotation_degrees = Vector3(-60, 30, 0)
	sun.shadow_enabled = true
	sun.shadow_opacity = SHADOW_OPACITY
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
	sun.directional_shadow_max_distance = 60.0
	_world.add_child(sun)
	_sun = sun

	_camera = Camera3D.new()
	_camera.fov = OVERHEAD_FOV
	_world.add_child(_camera)

	_terrain_material = ShaderMaterial.new()
	_terrain_material.shader = TerrainShader
	_floor_material = ShaderMaterial.new()
	_floor_material.shader = TerrainShader
	_floor_material.set_shader_parameter("is_floor", true)
	_box_mesh = BoxMesh.new()
	_box_mesh.surface_set_material(0, _terrain_material)
	_plane_mesh = _make_plane_mesh()
	_plane_mesh.surface_set_material(0, _floor_material)
	_creature_root = Node3D.new()
	_world.add_child(_creature_root)
	_item_root = Node3D.new()
	_world.add_child(_item_root)
	_disc_texture = _make_disc_texture()
	_token_outline_material = _make_token_outline_material()
	_player_token = _make_token("@", Color.WHITE, 1.0)
	_world.add_child(_player_token)
	_player_light = _make_light(Color(1.0, 0.85, 0.6))
	# プレイヤーの光源は周りのクリーチャーの影を落とす (地形は影を落とさないので軽い)
	_player_light.shadow_enabled = true
	_world.add_child(_player_light)
	_setup_target_markers()



func setup(game_node: Node) -> void:
	game = game_node
	catalog.load_definitions()
	catalog.set_color_provider(game.get_term_color)
	_load_terrain_textures()
	game.world_snapshot_changed.connect(_on_world_snapshot_changed)
	game.game_events.connect(_on_game_events)
	game.screen_state_changed.connect(_on_screen_state_changed)
	visibility_changed.connect(_on_visibility_changed)


## 床の板。凹凸 (シェーダーで頂点を動かす) のために縦横 4 つに分ける
func _make_plane_mesh() -> Mesh:
	var plane := PlaneMesh.new()
	plane.size = Vector2(1, 1)
	plane.subdivide_width = 3
	plane.subdivide_depth = 3
	return plane


## 範囲 1 つ分の箱・板の MultiMesh (範囲の中のグリッドごとに 1 インスタンス)
func _make_chunk_multimesh(mesh: Mesh, chunk: int) -> MultiMesh:
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_colors = true
	mm.use_custom_data = true
	mm.mesh = mesh
	mm.instance_count = CHUNK_SIZE * CHUNK_SIZE
	mm.custom_aabb = chunk_aabb()
	var instance := MultiMeshInstance3D.new()
	instance.multimesh = mm
	instance.position = _chunk_origins[chunk]
	# 壁が床に影を落とすと明るさの段階 (grid_color) が読みにくくなるので、影は受けるだけにする
	instance.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_world.add_child(instance)
	_chunk_nodes.append(instance)
	return mm


## 範囲の AABB (節の位置 = 範囲の中心からの相対)。custom_aabb にすると、インスタンスを書き換えても
## AABB を計算し直さず、隠したインスタンス (大きさ 0) で AABB が原点まで広がることもない
static func chunk_aabb() -> AABB:
	var half := CHUNK_SIZE * 0.5 + CHUNK_MARGIN
	return AABB(Vector3(-half, CHUNK_Y_LOW, -half), Vector3(half * 2.0, CHUNK_Y_HIGH - CHUNK_Y_LOW, half * 2.0))


## 地図の大きさに合わせて範囲を作る (大きさが変わらなければ何もしない)
func _ensure_chunks() -> void:
	var cx := ceili(float(_width) / CHUNK_SIZE)
	var cy := ceili(float(_height) / CHUNK_SIZE)
	if cx == _chunks_x and cy == _chunks_y and not _box_chunks.is_empty():
		return
	for node in _chunk_nodes:
		node.queue_free()
	_chunk_nodes.clear()
	for layer: FormLayer in _form_layers.values():
		layer.node.queue_free()
	_form_layers.clear()
	_box_chunks.clear()
	_plane_chunks.clear()
	_chunks_x = cx
	_chunks_y = cy
	_chunk_origins.resize(cx * cy)
	for c in cx * cy:
		_chunk_origins[c] = Vector3((c % cx + 0.5) * CHUNK_SIZE, 0.0, (c / cx + 0.5) * CHUNK_SIZE)
	for c in cx * cy:
		_box_chunks.append(_make_chunk_multimesh(_box_mesh, c))
		_plane_chunks.append(_make_chunk_multimesh(_plane_mesh, c))


## グリッドの添字 → 範囲の番号
func _chunk_of(i: int) -> int:
	return (i / _width / CHUNK_SIZE) * _chunks_x + (i % _width) / CHUNK_SIZE


## グリッドの添字 → 範囲の中のインスタンスの番号
func _slot_in_chunk(i: int) -> int:
	return ((i / _width) % CHUNK_SIZE) * CHUNK_SIZE + (i % _width) % CHUNK_SIZE


## ワールドの変換を範囲の節からの相対にする
func _to_chunk(xform: Transform3D, chunk: int) -> Transform3D:
	return Transform3D(xform.basis, xform.origin - _chunk_origins[chunk])


## 形の部品の層の登録名 (メッシュのキー | 材質のキー @ 範囲)
static func layer_id(key: String, chunk: int) -> String:
	return "%s@%d" % [key, chunk]


## 遠くでは描かない細かいメッシュか (草・花・茨・小さな瓦礫。末尾の "_<変化の番号>" は除いて見る)
static func is_detail_mesh(mesh_key: String) -> bool:
	var base := mesh_key
	var tail := mesh_key.get_slice("_", mesh_key.get_slice_count("_") - 1)
	if mesh_key.contains("_") and tail.is_valid_int():
		base = mesh_key.trim_suffix("_" + tail)
	return DETAIL_MESHES.has(base)


## 見た目の定義で使われている材質を読み、アルベド・法線・ORM の Texture2DArray にまとめてシェーダに渡す
## (#10051 段階 4、scripts/terrain_materials.gd)。層 0 は無地。見つからない材質は無地で描く
func _load_terrain_textures() -> void:
	var materials: Variant = catalog.definitions.get("materials", {})
	var built := TerrainMaterials.build(collect_texture_names(catalog.definitions), materials if materials is Dictionary else {})
	_texture_layers = built["layers"]
	_layer_tints = built["tints"]
	_material_sources = built["sources"]
	_terrain_textures = _make_texture_array(built["albedo"])
	_terrain_normals = _make_texture_array(built["normal"])
	_terrain_orm = _make_texture_array(built["orm"])
	for material in _all_terrain_materials():
		_bind_terrain_textures(material)
	_terrain_visual_cache.clear()


static func _make_texture_array(images: Array[Image]) -> Texture2DArray:
	var array := Texture2DArray.new()
	array.create_from_images(images)
	return array


func _bind_terrain_textures(material: ShaderMaterial) -> void:
	if _terrain_textures == null:
		return
	material.set_shader_parameter("terrain_textures", _terrain_textures)
	material.set_shader_parameter("terrain_normals", _terrain_normals)
	material.set_shader_parameter("terrain_orm", _terrain_orm)


## 層の色合いの掛け方 (TerrainMaterials.tint_color に渡す値)
func _layer_tint(layer: int) -> float:
	return _layer_tints[layer] if layer >= 0 and layer < _layer_tints.size() else 1.0


## 材質の出どころ (名前 → TerrainMaterials.resolve_source の結果。確認用)
func material_sources() -> Dictionary:
	return _material_sources


var _terrain_textures: Texture2DArray
var _terrain_normals: Texture2DArray
var _terrain_orm: Texture2DArray
var _layer_tints := PackedFloat32Array([1.0])
var _material_sources := {}


## テクスチャ・タイルを共有する地形の材質 (液体は除く)
func _all_terrain_materials() -> Array:
	var materials: Array = [_terrain_material, _floor_material]
	for material: ShaderMaterial in _form_materials.values():
		if material.shader != TerrainLiquidShader:
			materials.append(material)
	return materials


## 見た目の定義で使われているテクスチャの名前 (重複なし、出てきた順)。
## terrain の by_shape / by_tag / by_flag と、場面 (by_dungeon / by_floor_kind) の中の同じ節を見る
static func collect_texture_names(definitions: Dictionary) -> Array[String]:
	var names: Array[String] = []
	var terrain: Variant = definitions.get("terrain", {})
	if not (terrain is Dictionary):
		return names
	var owners: Array = [terrain]
	for scene_section in ["by_dungeon", "by_floor_kind"]:
		var scenes: Variant = terrain.get(scene_section, {})
		if scenes is Dictionary:
			for scene in scenes.values():
				if scene is Dictionary:
					owners.append(scene)
	for owner: Dictionary in owners:
		var entries: Array = []
		for section in ["by_shape", "by_tag"]:
			var table: Variant = owner.get(section, {})
			if table is Dictionary:
				entries.append_array(table.values())
		var rules: Variant = owner.get("by_flag", [])
		if rules is Array:
			entries.append_array(rules)
		for entry in entries:
			if not (entry is Dictionary):
				continue
			for key in ["texture", "ground_texture"]:
				var name := str(entry.get(key, ""))
				if name != "" and not names.has(name):
					names.append(name)
	return names


func _make_light(color: Color) -> OmniLight3D:
	var light := OmniLight3D.new()
	light.light_color = color
	light.light_energy = 1.6
	light.omni_attenuation = 1.2
	light.shadow_enabled = false
	return light


## 光の半径 (グリッド) に合わせて光を置く。0 なら消す
static func _place_light(light: OmniLight3D, pos: Vector2i, radius: int) -> void:
	light.visible = radius > 0
	light.omni_range = radius + 0.75
	light.position = Vector3(pos.x + 0.5, 0.9, pos.y + 0.5)


## グリッドの明るさの段階 (0 = 視界内で明るい / 1 = 視界内だが暗い / 2 = 記憶だけ)。grid_color() と同じ分け方
static func brightness_state(flags: int, blind: bool) -> int:
	var in_view := (flags & GRID_IN_VIEW) != 0 and not blind
	if in_view and (flags & GRID_LIT) != 0:
		return 0
	return 1 if in_view else 2


## 色を明るさの段階ごとに 3 つ作る (grid_color() と同じ結果。形の役割の色を前もって作っておく)
static func colors_by_state(base: Color) -> Array:
	return [grid_color(base, GRID_IN_VIEW | GRID_LIT, false), grid_color(base, GRID_IN_VIEW, false), grid_color(base, 0, false)]


## グリッドの明るさの段階に合わせて色を変える
static func grid_color(base: Color, flags: int, blind: bool) -> Color:
	var in_view := (flags & GRID_IN_VIEW) != 0 and not blind
	if in_view and (flags & GRID_LIT) != 0:
		return base
	if in_view:
		var dim := base * UNLIT_BRIGHTNESS
		dim.a = 1.0
		return dim
	var memory := Color.from_hsv(base.h, base.s * MEMORY_SATURATION, base.v * MEMORY_BRIGHTNESS)
	return memory


func _make_glyph(text: String, color: Color, scale_factor: float) -> Label3D:
	var label := Label3D.new()
	label.text = text
	label.modulate = color
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.pixel_size = 0.02 * scale_factor
	label.font_size = 48
	label.outline_size = 8
	label.no_depth_test = false
	return label


# ---- クリーチャーとプレイヤーの立体の文字・影・足元の円 ----

## 平行光と環境光の強さ。平行光を強めにして影が見えるようにし、そのぶん環境光を落とす
const SUN_ENERGY := 0.7
const AMBIENT_LEVEL := 0.38
const SHADOW_OPACITY := 1.0
## 立体の文字の大きさ (scale 1.0 で高さ約 0.8 グリッド)・押し出しの厚み・カメラ側から見た後ろへの傾き
const TOKEN_PIXEL_SIZE := 0.017
const TOKEN_FONT_SIZE := 48
const TOKEN_DEPTH := 0.12
const TOKEN_TILT_DEG := 15.0
## 文字が暗い所で沈まないよう、色の一部を自己発光させる
const TOKEN_EMISSION := 0.35
## 足元の円の直径 (グリッド = 1.0)・中心の濃さ・高さ (床の板より上、射線の印より下)
const DISC_SIZE := 0.95
const DISC_ALPHA := 0.35
const DISC_HEIGHT := 0.02

## 立体の文字の縁取り: 法線方向へ膨らませた裏面を黒で描く (背面法)。太さはグリッド = 1.0 の単位
const TOKEN_OUTLINE_WIDTH := 0.035
const TOKEN_OUTLINE_COLOR := Color(0, 0, 0)

var _disc_texture: Texture2D
var _token_outline_material: StandardMaterial3D


## 足元の円のテクスチャ: 中心から外へ透明になる放射状のグラデーション
static func _make_disc_texture() -> Texture2D:
	var gradient := Gradient.new()
	gradient.set_offset(0, 0.0)
	gradient.set_color(0, Color(1, 1, 1, 1))
	gradient.set_offset(1, 1.0)
	gradient.set_color(1, Color(1, 1, 1, 0))
	gradient.add_point(0.55, Color(1, 1, 1, 0.55))
	var texture := GradientTexture2D.new()
	texture.gradient = gradient
	texture.fill = GradientTexture2D.FILL_RADIAL
	texture.fill_from = Vector2(0.5, 0.5)
	texture.fill_to = Vector2(0.5, 0.0)
	texture.width = 64
	texture.height = 64
	return texture


## 縁取りの材質: 表を描かずに裏面だけを法線方向へ膨らませて描くので、文字の輪郭の外側に縁が出る
static func _make_token_outline_material() -> StandardMaterial3D:
	var outline := StandardMaterial3D.new()
	outline.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	outline.albedo_color = TOKEN_OUTLINE_COLOR
	outline.cull_mode = BaseMaterial3D.CULL_FRONT
	outline.grow = true
	outline.grow_amount = TOKEN_OUTLINE_WIDTH
	_draw_after_markers(outline)
	return outline


## 照準の輪・射線の印 (奥行きを無視する半透明、優先度 -1) より後に描き、印が文字を隠さないようにする。
## 不透明のままだと半透明より先に描かれ、奥行きを無視する印に上から塗られてしまう。
## 奥行きの先描き (depth pre-pass) なら半透明の扱いでも影を落とし、前後関係も保てる
static func _draw_after_markers(material: StandardMaterial3D) -> void:
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_DEPTH_PRE_PASS
	material.render_priority = 0


## クリーチャー・プレイヤー 1 体分の節: 子 0 = 立体の文字 (Glyph)、子 1 = 足元の円 (Disc)。
## 節の位置はグリッドの床の中心 (高さ 0)
func _make_token(text: String, color: Color, scale_factor: float) -> Node3D:
	var token := Node3D.new()
	var glyph := MeshInstance3D.new()
	glyph.name = "Glyph"
	var mesh := TextMesh.new()
	mesh.font_size = TOKEN_FONT_SIZE
	mesh.depth = TOKEN_DEPTH
	mesh.vertical_alignment = VERTICAL_ALIGNMENT_BOTTOM
	glyph.mesh = mesh
	var material := StandardMaterial3D.new()
	material.roughness = 0.6
	material.emission_enabled = true
	_draw_after_markers(material)
	material.next_pass = _token_outline_material
	glyph.material_override = material
	glyph.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON
	token.add_child(glyph)

	var disc := MeshInstance3D.new()
	disc.name = "Disc"
	var plane := PlaneMesh.new()
	plane.size = Vector2(DISC_SIZE, DISC_SIZE)
	disc.mesh = plane
	var disc_material := StandardMaterial3D.new()
	disc_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	disc_material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	disc_material.albedo_texture = _disc_texture
	disc.material_override = disc_material
	disc.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	disc.position = Vector3(0, DISC_HEIGHT, 0)
	token.add_child(disc)
	_set_token(token, text, color, scale_factor)
	_face_token_to_camera(token)
	return token


func _set_token(token: Node3D, text: String, color: Color, scale_factor: float) -> void:
	var glyph: MeshInstance3D = token.get_child(0)
	var mesh: TextMesh = glyph.mesh
	mesh.text = text
	mesh.pixel_size = TOKEN_PIXEL_SIZE * scale_factor
	var material: StandardMaterial3D = glyph.material_override
	material.albedo_color = color
	material.emission = color
	material.emission_energy_multiplier = TOKEN_EMISSION
	var disc := token.get_node_or_null("Disc") as MeshInstance3D
	if disc != null:
		(disc.material_override as StandardMaterial3D).albedo_color = disc_color(color)


## 足元の円の色: クリーチャーの色を明るめに寄せ、中心の濃さを DISC_ALPHA にする
static func disc_color(color: Color) -> Color:
	var tint := color.lerp(Color.WHITE, 0.3)
	tint.a = DISC_ALPHA
	return tint


## 立体の文字 (とタイルの立像) をカメラの水平方向へ向け、少し後ろへ傾けて上から読みやすくする
func _face_token_to_camera(token: Node3D) -> void:
	var glyph: Node3D = token.get_child(0)
	# 一人称の視点では目の高さから見るので、文字を後ろへ傾けない
	var tilt := 0.0 if _is_first_person_view() else TOKEN_TILT_DEG
	glyph.rotation = Vector3(-deg_to_rad(tilt), -_camera_yaw, 0.0)
	var standee := token.get_node_or_null("Standee") as Node3D
	if standee != null:
		standee.rotation = glyph.rotation


## 床アイテムの大きさ (クリーチャーの文字を 1.0 として) と、寝かせた文字の中心の高さ (厚みの半分だけ床から浮かせる)
const ITEM_TOKEN_SCALE := 0.75
const ITEM_TOKEN_HEIGHT := TOKEN_DEPTH * ITEM_TOKEN_SCALE * 0.5 + 0.01


## 床アイテム 1 つ分の節: 子 0 = 床に寝かせた立体の文字 (Glyph)。足元の円は付けない。
## 文字の上端がカメラの奥を向くよう寝かせるので、カメラから見て正しい向きで読める
func _make_item_token(text: String, color: Color) -> Node3D:
	var token := Node3D.new()
	var glyph := MeshInstance3D.new()
	glyph.name = "Glyph"
	var mesh := TextMesh.new()
	mesh.font_size = TOKEN_FONT_SIZE
	mesh.depth = TOKEN_DEPTH * ITEM_TOKEN_SCALE
	glyph.mesh = mesh
	var material := StandardMaterial3D.new()
	material.roughness = 0.6
	material.emission_enabled = true
	_draw_after_markers(material)
	material.next_pass = _token_outline_material
	glyph.material_override = material
	# 床に寝かせた薄い文字の影はほとんど見えないので落とさない (影を落とすものの絞り込み、#10051 段階 6)
	glyph.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	token.add_child(glyph)
	_set_token(token, text, color, ITEM_TOKEN_SCALE)
	_lay_item_token(token)
	return token


## 床アイテムの文字 (とタイル) を床に寝かせ (表を上へ)、カメラの水平の向きに合わせて回す
func _lay_item_token(token: Node3D) -> void:
	var glyph: Node3D = token.get_child(0)
	glyph.rotation = Vector3(-PI / 2.0, -_camera_yaw, 0.0)
	var standee := token.get_node_or_null("Standee") as Node3D
	if standee != null:
		standee.rotation = glyph.rotation


# ---- Original32 のタイル ----

## タイルの画像を読んで、地形と立像の材質に渡す。タイル表示中でない・画像が無いなら偽
func _prepare_tile_atlas() -> bool:
	if _tile_material != null:
		return true
	if game == null or not game.has_method("get_original32_atlas"):
		return false
	var atlas: Dictionary = game.get_original32_atlas()
	if atlas.is_empty():
		return false
	_tile_material = ShaderMaterial.new()
	_tile_material.shader = TileStandeeShader
	for material: ShaderMaterial in [_tile_material, _terrain_material, _floor_material]:
		material.set_shader_parameter("tile_atlas", atlas["texture"])
		material.set_shader_parameter("tile_columns", int(atlas["columns"]))
		material.set_shader_parameter("tile_page_rows", int(atlas["page_rows"]))
	return true


## クリーチャー・プレイヤー・床アイテムの節にタイルの板 (Standee) を出す・隠す。
## タイルがあれば立体の文字の代わりにタイルを見せ、無ければ (-1・タイル表示中でない) 文字に戻す。
## 床アイテム (足元の円が無い節) は床に寝かせ、それ以外は足元から立てる。
## size は寝かせる板なら一辺の長さ、立てる板ならクリーチャーの見た目の大きさ (STANDEE_SIZE に掛ける)
func _set_token_tile(token: Node3D, tile: int, tint: Color, size: float) -> void:
	var glyph: Node3D = token.get_child(0)
	var standee := token.get_node_or_null("Standee") as MeshInstance3D
	var show := _use_tiles and tile >= 0 and _tile_material != null
	glyph.visible = not show
	if not show:
		if standee != null:
			standee.visible = false
		return
	var lying := token.get_node_or_null("Disc") == null
	if standee == null:
		standee = MeshInstance3D.new()
		standee.name = "Standee"
		standee.mesh = QuadMesh.new()
		standee.material_override = _tile_material
		# 床に寝かせる板 (床アイテム) は影を落とさない。立てる板はその節の影の設定に従う
		standee.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF if lying else glyph.cast_shadow
		token.add_child(standee)
		standee.rotation = glyph.rotation
	var quad: QuadMesh = standee.mesh
	var edge := size if lying else STANDEE_SIZE * size
	quad.size = Vector2(edge, edge)
	# 立てる板は足元を節の位置 (床) に合わせる。寝かせる板は中心を合わせる
	quad.center_offset = Vector3.ZERO if lying else Vector3(0, edge / 2.0, 0)
	standee.set_instance_shader_parameter("tile_index", tile)
	standee.set_instance_shader_parameter("tint", tint)
	standee.visible = true


## 影を落とすクリーチャーを、視界内でプレイヤーに近いもの (SHADOW_CASTER_RADIUS) に絞る
func _update_shadow_casters() -> void:
	for token: Node3D in _creature_tokens.values():
		var grid := InputIntents.world_to_floor(token.position)
		var near := maxi(absi(grid.x - _player.x), absi(grid.y - _player.y)) <= SHADOW_CASTER_RADIUS
		set_token_shadow(token, near and bool(token.get_meta("in_view", false)))


## 節の立体の文字・立像の板が影を落とすか
static func set_token_shadow(token: Node3D, on: bool) -> void:
	var setting := GeometryInstance3D.SHADOW_CASTING_SETTING_ON if on else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	for part_name in ["Glyph", "Standee"]:
		var part := token.get_node_or_null(part_name) as GeometryInstance3D
		if part != null:
			part.cast_shadow = setting


func _face_tokens_to_camera() -> void:
	if _player_token != null:
		_face_token_to_camera(_player_token)
	for token: Node3D in _creature_tokens.values():
		_face_token_to_camera(token)
	for token: Node3D in _item_labels.values():
		_lay_item_token(token)


## 見せ始めたら、溜まっている変化を取り込む (見ていない間も world_snapshot_changed は来る)
func _on_visibility_changed() -> void:
	if visible:
		_pull()


func _on_world_snapshot_changed(_new_version: int) -> void:
	if visible:
		_pull()


func _pull() -> void:
	if game == null:
		return
	var changes: Dictionary = game.get_world_snapshot_changes(_version)
	if changes.is_empty():
		return
	# タイル表示に切り替わった・戻ったら、全グリッドの見た目が変わるので全体を作り直す
	var use_tiles := changes.has("tiles") and _prepare_tile_atlas()
	if use_tiles != _use_tiles:
		_use_tiles = use_tiles
		if not changes["full"]:
			changes = game.get_world_snapshot_changes(0)
			if changes.is_empty():
				return
	# ダンジョン・フロアの種類が変わったら、地形の見た目 (場面ごとの定義) を全体で決め直す
	if catalog._dungeons.is_empty():
		catalog.set_dungeon_catalog(game.get_dungeon_catalog())
	var dungeon_id := int(changes.get("dungeon_id", 0))
	if catalog.set_floor_context(dungeon_id, str(changes.get("floor_kind", ""))) or dungeon_id != _dungeon_id:
		_dungeon_id = dungeon_id
		_artificial = catalog.is_artificial_floor()
		_terrain_visual_cache.clear()
		_solid_lut = PackedByteArray()
		if not changes["full"]:
			changes = game.get_world_snapshot_changes(0)
			if changes.is_empty():
				return
	var start := Time.get_ticks_usec()
	var blind: bool = changes.get("player_blind", false)
	var blind_changed := blind != _blind
	_blind = blind
	if changes["full"]:
		_rebuild(changes)
		last_full_build_ms = (Time.get_ticks_usec() - start) / 1000.0
	else:
		_apply_changes(changes)
		if blind_changed:
			# 盲目になった・治ったら、全グリッドの明るさが変わる
			# (まだ形に描き直していないグリッドは箱・板のまま色だけ変える)
			for i in _width * _height:
				_update_grid(i, i >= _form_ready.size() or _form_ready[i] == 1)
		last_update_ms = (Time.get_ticks_usec() - start) / 1000.0
	_sync_creatures(changes["creatures"])
	_set_token_tile(_player_token, int(changes.get("player_tile", -1)), Color.WHITE, 1.0)
	_player = Vector2i(changes["player_x"], changes["player_y"])
	_player_token.position = InputIntents.floor_to_world(_player)
	_update_shadow_casters()
	# 雰囲気はプレイヤーの位置が決まってから当てる (パーティクルの先行生成をプレイヤーの周りで行うため)
	_sync_atmosphere(bool(changes.get("is_daytime", true)))
	_place_particles()
	_place_light(_player_light, _player, int(changes.get("player_light_radius", 0)) if not _blind else 0)
	_sync_glow_lights()
	_version = changes["version"]
	_update_camera()


func _rebuild(full: Dictionary) -> void:
	if _width != int(full["width"]) or _height != int(full["height"]) or catalog._terrains.is_empty():
		catalog.set_terrain_catalog(game.get_terrain_catalog())
		_terrain_visual_cache.clear()
		_solid_lut = PackedByteArray()
	_width = full["width"]
	_height = full["height"]
	_ensure_chunks()
	_terrain = full["terrain"]
	_flags = full["flags"]
	_tvals = full["object_tvals"]
	_object_symbols = full.get("object_symbols", PackedByteArray())
	_symbols = full["symbols"]
	_tiles = full.get("tiles", PackedInt32Array()) if _use_tiles else PackedInt32Array()
	var count := _width * _height
	_grid_kind.resize(count)
	_grid_parts.resize(count)
	_form_ready.resize(count)
	_glow_grids.clear()
	var player := Vector2i(int(full.get("player_x", 0)), int(full.get("player_y", 0)))
	var buckets := {} ## プレイヤーからの距離 → 後で形に描き直すグリッドの添字
	for label in _item_labels.values():
		label.queue_free()
	_item_labels.clear()
	for label in _terrain_labels.values():
		label.queue_free()
	_terrain_labels.clear()

	# 全体はインスタンスを 1 つずつ設定せず、バッファ (変換 12 + 色 4 + カスタムデータ 4 の float) をまとめて渡す
	# 並びは範囲ごと (範囲 c のインスタンス s は c * CHUNK_SIZE^2 + s 番目)。最後に範囲ごとに切り出して渡す
	var per_chunk := CHUNK_SIZE * CHUNK_SIZE
	var box_buffer := PackedFloat32Array()
	var plane_buffer := PackedFloat32Array()
	box_buffer.resize(_box_chunks.size() * per_chunk * INSTANCE_STRIDE)
	plane_buffer.resize(_box_chunks.size() * per_chunk * INSTANCE_STRIDE)
	for layer: FormLayer in _form_layers.values():
		layer.bulk_begin()
	for i in count:
		var near := maxi(absi(i % _width - player.x), absi(i / _width - player.y))
		var placed := _compute_grid(i, near <= FORM_SYNC_RADIUS)
		_form_ready[i] = 1
		if near > FORM_SYNC_RADIUS and not _use_tiles and _terrain[i] >= 0 and _terrain_visual(_terrain[i])[8] != "":
			_form_ready[i] = 0
			if not buckets.has(near):
				buckets[near] = PackedInt32Array()
			buckets[near].append(i)
		_grid_kind[i] = placed[0]
		var target := box_buffer if placed[0] == KIND_BOX else plane_buffer
		var chunk := _chunk_of(i)
		var slot := chunk * per_chunk + _slot_in_chunk(i)
		if placed[0] == KIND_BOX or placed[0] == KIND_PLANE or placed[0] == KIND_FORM:
			_write_instance(target, slot, _to_chunk(placed[1], chunk), placed[2], placed[9])
		else:
			# 置かないインスタンスは大きさ 0 にする (バッファの既定の 0 は変換も 0 だが、明示しておく)
			_write_instance(target, slot, HIDDEN, Color.BLACK, Color())
		var keys: Array = []
		for part: Array in placed[8]:
			keys.append(part[0])
			var layer := _form_layer(part[0], chunk, true)
			if layer != null:
				layer.bulk_add(i, part[1], part[2], part[3])
		_grid_parts[i] = keys
		_update_terrain_label(i, placed)
		_update_item(i)
	var stride := per_chunk * INSTANCE_STRIDE
	for c in _box_chunks.size():
		_box_chunks[c].buffer = box_buffer.slice(c * stride, (c + 1) * stride)
		_plane_chunks[c].buffer = plane_buffer.slice(c * stride, (c + 1) * stride)
	for layer: FormLayer in _form_layers.values():
		layer.bulk_end()
	_pending_forms = PackedInt32Array()
	_pending_pos = 0
	var distances := buckets.keys()
	distances.sort()
	for distance in distances:
		_pending_forms.append_array(buckets[distance])
	last_changed_grids = count


## MultiMesh の 1 インスタンスの float の数 (変換 12 + 色 4 + カスタムデータ 4)
const INSTANCE_STRIDE := 20

## バッファの i 番目に変換・色・カスタムデータを書く
## (MultiMesh の TRANSFORM_3D + 色 + カスタムデータの並び: 3x4 の行優先 + RGBA + RGBA)
static func _write_instance(buffer: PackedFloat32Array, i: int, xform: Transform3D, color: Color, custom: Color) -> void:
	var o := i * INSTANCE_STRIDE
	var b := xform.basis
	buffer[o + 0] = b.x.x
	buffer[o + 1] = b.y.x
	buffer[o + 2] = b.z.x
	buffer[o + 3] = xform.origin.x
	buffer[o + 4] = b.x.y
	buffer[o + 5] = b.y.y
	buffer[o + 6] = b.z.y
	buffer[o + 7] = xform.origin.y
	buffer[o + 8] = b.x.z
	buffer[o + 9] = b.y.z
	buffer[o + 10] = b.z.z
	buffer[o + 11] = xform.origin.z
	buffer[o + 12] = color.r
	buffer[o + 13] = color.g
	buffer[o + 14] = color.b
	buffer[o + 15] = color.a
	buffer[o + 16] = custom.r
	buffer[o + 17] = custom.g
	buffer[o + 18] = custom.b
	buffer[o + 19] = custom.a


## 箱・板のカスタムデータ: テクスチャの層、タイルの番号 + 1、凹凸の大きさ、違う地形と接する辺のビット
static func _box_plane_custom(layer: int, tile: int, relief: float, seam: int) -> Color:
	return Color(float(layer), float(tile + 1), relief, float(seam))


## 形の部品を置く層 (メッシュごとの MultiMesh)。グリッドの添字 → 置き場所 (slot) を覚え、
## 差分では変わったグリッドだけを書き換える。外すときは末尾の置き場所を空いたところへ詰める
class FormLayer:
	var mm: MultiMesh
	var node: MultiMeshInstance3D
	var origin := Vector3.ZERO ## 節の位置 (範囲の中心)。インスタンスの位置はここからの相対
	var slot_of := {} ## グリッド → 置き場所 (全体を作り直した後は、差分が来たときに grid_of から作る)
	var grid_of := PackedInt32Array()
	var count := 0
	var _indexed := true
	var _bulk := PackedFloat32Array()
	var _bulk_active := false

	func _init(mesh: Mesh, material: Material, parent: Node3D, at: Vector3, aabb: AABB, lod_distance: float) -> void:
		origin = at
		mm = MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_colors = true
		mm.use_custom_data = true
		mm.mesh = mesh
		mm.custom_aabb = aabb
		node = MultiMeshInstance3D.new()
		node.multimesh = mm
		node.material_override = material
		node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		node.position = at
		if lod_distance > 0.0:
			node.visibility_range_end = lod_distance
			node.visibility_range_end_margin = DETAIL_LOD_MARGIN
		parent.add_child(node)

	func _ensure_index() -> void:
		if _indexed:
			return
		slot_of.clear()
		for slot in count:
			slot_of[grid_of[slot]] = slot
		_indexed = true

	func _grow(need: int) -> void:
		var capacity := maxi(64, mm.instance_count * 2)
		while capacity < need:
			capacity *= 2
		var old := mm.buffer if mm.instance_count > 0 else PackedFloat32Array()
		mm.instance_count = capacity
		old.resize(capacity * INSTANCE_STRIDE)
		mm.buffer = old
		grid_of.resize(capacity)

	func put(grid: int, xform: Transform3D, color: Color, custom: Color) -> void:
		_ensure_index()
		var slot: int = slot_of.get(grid, -1)
		if slot < 0:
			if count >= mm.instance_count:
				_grow(count + 1)
			slot = count
			count += 1
			slot_of[grid] = slot
			grid_of[slot] = grid
			mm.visible_instance_count = count
		mm.set_instance_transform(slot, Transform3D(xform.basis, xform.origin - origin))
		mm.set_instance_color(slot, color)
		mm.set_instance_custom_data(slot, custom)

	func remove(grid: int) -> void:
		_ensure_index()
		var slot: int = slot_of.get(grid, -1)
		if slot < 0:
			return
		var last := count - 1
		if slot != last:
			mm.set_instance_transform(slot, mm.get_instance_transform(last))
			mm.set_instance_color(slot, mm.get_instance_color(last))
			mm.set_instance_custom_data(slot, mm.get_instance_custom_data(last))
			var moved := grid_of[last]
			grid_of[slot] = moved
			slot_of[moved] = slot
		slot_of.erase(grid)
		count = last
		mm.visible_instance_count = count

	## 全体を作り直す: bulk_begin() → bulk_add() を繰り返す → bulk_end()
	func bulk_begin() -> void:
		_bulk = PackedFloat32Array()
		_bulk.resize(64 * INSTANCE_STRIDE)
		grid_of.resize(64)
		count = 0
		_bulk_active = true

	func bulk_add(grid: int, xform: Transform3D, color: Color, custom: Color) -> void:
		if not _bulk_active:
			bulk_begin()
		if (count + 1) * INSTANCE_STRIDE > _bulk.size():
			_bulk.resize(_bulk.size() * 2)
			grid_of.resize(grid_of.size() * 2)
		var o := count * INSTANCE_STRIDE
		var b := xform.basis
		var p := xform.origin - origin
		_bulk[o] = b.x.x
		_bulk[o + 1] = b.y.x
		_bulk[o + 2] = b.z.x
		_bulk[o + 3] = p.x
		_bulk[o + 4] = b.x.y
		_bulk[o + 5] = b.y.y
		_bulk[o + 6] = b.z.y
		_bulk[o + 7] = p.y
		_bulk[o + 8] = b.x.z
		_bulk[o + 9] = b.y.z
		_bulk[o + 10] = b.z.z
		_bulk[o + 11] = p.z
		_bulk[o + 12] = color.r
		_bulk[o + 13] = color.g
		_bulk[o + 14] = color.b
		_bulk[o + 15] = color.a
		_bulk[o + 16] = custom.r
		_bulk[o + 17] = custom.g
		_bulk[o + 18] = custom.b
		_bulk[o + 19] = custom.a
		grid_of[count] = grid
		count += 1

	func bulk_end() -> void:
		if not _bulk_active:
			return
		_bulk_active = false
		mm.instance_count = _bulk.size() / INSTANCE_STRIDE
		mm.buffer = _bulk
		mm.visible_instance_count = count
		_bulk = PackedFloat32Array()
		_indexed = false


## 層のキー (メッシュのキー | 材質のキー) と範囲から層を返す (無ければ作る)。メッシュを作れなければ null
func _form_layer(key: String, chunk: int, bulk: bool = false) -> FormLayer:
	var id := layer_id(key, chunk)
	if _form_layers.has(id):
		return _form_layers[id]
	var mesh_key := key.get_slice("|", 0)
	var mesh := TerrainForms.get_mesh(mesh_key)
	if mesh == null:
		push_warning("unknown terrain form mesh: " + mesh_key)
		return null
	var layer := FormLayer.new(mesh, _form_material(key.get_slice("|", 1)), _world, _chunk_origins[chunk], chunk_aabb(), DETAIL_LOD_DISTANCE if is_detail_mesh(mesh_key) else 0.0)
	_form_layers[id] = layer
	if bulk:
		layer.bulk_begin()
	return layer


## 材質のキーから材質を返す (無ければ作る)。
## "liquid" / "form" / "wall:<作り>:<ずらす量>:<粗さ>:<不透明度>"
func _form_material(key: String) -> ShaderMaterial:
	if _form_materials.has(key):
		return _form_materials[key]
	var material := ShaderMaterial.new()
	if key == "liquid":
		material.shader = TerrainLiquidShader
	else:
		var jitter := 0.0
		var roughness := 0.85
		var alpha := 1.0
		if key.begins_with("wall:"):
			var parts := key.split(":")
			jitter = float(parts[2])
			roughness = float(parts[3])
			alpha = float(parts[4])
		material.shader = TerrainGlassShader if alpha < 1.0 else TerrainShader
		material.set_shader_parameter("jitter", jitter)
		material.set_shader_parameter("roughness_value", roughness)
		material.set_shader_parameter("alpha_value", alpha)
		_bind_terrain_textures(material)
	_form_materials[key] = material
	return material


func _apply_changes(changes: Dictionary) -> void:
	var indices: PackedInt32Array = changes["indices"]
	var terrain: PackedInt32Array = changes["terrain"]
	var flags: PackedByteArray = changes["flags"]
	var tvals: PackedByteArray = changes["object_tvals"]
	var object_symbols: PackedByteArray = changes.get("object_symbols", PackedByteArray())
	var symbols: PackedByteArray = changes["symbols"]
	var tiles: PackedInt32Array = changes.get("tiles", PackedInt32Array())
	for n in indices.size():
		var i := indices[n]
		_terrain[i] = terrain[n]
		_flags[i] = flags[n]
		_tvals[i] = tvals[n]
		if object_symbols.size() >= (n + 1) * 2 and _object_symbols.size() >= (i + 1) * 2:
			_object_symbols[i * 2] = object_symbols[n * 2]
			_object_symbols[i * 2 + 1] = object_symbols[n * 2 + 1]
		for k in 4:
			_symbols[i * 4 + k] = symbols[n * 4 + k]
		if _use_tiles and tiles.size() >= (n + 1) * 2 and _tiles.size() >= (i + 1) * 2:
			_tiles[i * 2] = tiles[n * 2]
			_tiles[i * 2 + 1] = tiles[n * 2 + 1]
	# 壁のつながり・扉の向き・床の境目は隣のグリッドで変わるので、変わったグリッドの隣も描き直す
	var dirty := {}
	for n in indices.size():
		var i := indices[n]
		dirty[i] = true
		var x := i % _width
		var y := i / _width
		for dir: Array in TerrainForms.DIRECTIONS:
			var nx: int = x + dir[1].x
			var ny: int = y + dir[1].y
			if nx >= 0 and ny >= 0 and nx < _width and ny < _height:
				dirty[ny * _width + nx] = true
	for i: int in dirty:
		_update_grid(i)
	last_changed_grids = indices.size()


## 地形 ID ごとに解決した見た目
## [0 KIND_*, 1 大きさの Basis, 2 高さ, 3 色, 4 テクスチャの層, 5 文字, 6 文字の色, 7 沈める量,
##  8 形の名前 ("" なら形なし), 9 定義 (params), 10 壁としてつながるか, 11 床の凹凸, 12 足元の床のテクスチャの層,
##  13 足元の床の色, 14 光の定義 (無ければ {}), 15 発光の強さ, 16 定義の色, 17 形の材質のキー, 18 壁の作りの名前,
##  19 役割ごとの色 (明るさの段階ごとの 3 つ), 20 メッシュのキー → 層のキー, 21 足元の床の色 (段階ごと),
##  22 文字の色 (段階ごと)]
## 文字は KIND_GLYPH の地形と、定義で "overlay_glyph" を指定した地形 (罠など) だけが持つ ("" なら立てない)
## 地形の種類は数百しかないので、グリッドごとに解決し直さない
var _terrain_visual_cache := {}


func _terrain_visual(terrain_id: int) -> Array:
	var cached: Array = _terrain_visual_cache.get(terrain_id, [])
	if not cached.is_empty():
		return cached
	var visual := catalog.resolve_terrain(terrain_id)
	var kind: String = visual["kind"]
	var color: Color = visual.get("color", Color.WHITE)
	var height: float = visual.get("height", 1.0)
	var s: float = visual.get("scale", 1.0)
	var placed_kind := KIND_PLANE
	if kind == "box":
		placed_kind = KIND_BOX
	elif kind == "none":
		placed_kind = KIND_NONE
	elif kind == "glyph":
		placed_kind = KIND_GLYPH
	var glyph := ""
	if placed_kind == KIND_GLYPH or visual.get("overlay_glyph", false):
		glyph = visual.get("glyph", "")
	var glyph_color := color
	var layer: int = _texture_layers.get(visual.get("texture", ""), 0)
	var form: String = visual.get("form", "")
	var params: Dictionary = visual.get("params", {})
	# 写真の素材は端末の色を色合いの補正に留める (材質の tint。生成テクスチャはそのまま掛ける)
	var surface_color := TerrainMaterials.tint_color(color, _layer_tint(layer))
	if placed_kind != KIND_GLYPH:
		color = surface_color
	# 未対応のメッシュ・スプライトは、いまは床の板で代用する
	var plane_color := color * (TEXTURED_PLANE_BRIGHTNESS if layer > 0 else PLANE_BRIGHTNESS)
	plane_color.a = 1.0
	if placed_kind == KIND_PLANE:
		color = plane_color
	var sink: float = visual.get("sink", 0.0)
	var solid := placed_kind == KIND_BOX or form in TerrainForms.SOLID_FORMS
	var ground_layer: int = _texture_layers.get(str(params.get("ground_texture", visual.get("texture", ""))), 0)
	var ground_color: Color = Color.html(params["ground_color"]) if params.has("ground_color") else visual.get("color", Color.WHITE) * 0.8
	ground_color = TerrainMaterials.tint_color(ground_color, _layer_tint(ground_layer)) * (TEXTURED_PLANE_BRIGHTNESS if ground_layer > 0 else PLANE_BRIGHTNESS)
	ground_color.a = 1.0
	var light: Dictionary = visual.get("light", {})
	# 形の材質のキーと、役割ごとの色 (グリッドごとに決め直さない)
	var material_key := "form"
	var style_name := ""
	if form == "wall":
		var style := TerrainForms.wall_style(params, _artificial)
		style_name = style["name"]
		material_key = "wall:%s:%.3f:%.3f:%.3f" % [style_name, style["jitter"], style["roughness"], style["alpha"]]
	elif form == "liquid":
		material_key = "liquid"
	var role_colors := { "main": surface_color * FORM_BRIGHTNESS, "ground": ground_color }
	for role in TerrainForms.ROLE_COLORS:
		var key: String = role + "_color"
		role_colors[role] = Color.html(params[key]) if params.has(key) else TerrainForms.ROLE_COLORS[role]
	for role in role_colors:
		var c: Color = role_colors[role]
		c.a = 1.0
		role_colors[role] = colors_by_state(c)
	cached = [placed_kind, Basis().scaled(Vector3(s, height, s)), height, color, layer, glyph, glyph_color, sink,
			form, params, solid, float(params.get("relief", 0.0)), ground_layer, ground_color, light, float(visual.get("emission", 0.0)),
			visual.get("color", Color.WHITE), material_key, style_name, role_colors, {}, colors_by_state(ground_color), colors_by_state(glyph_color)]
	_terrain_visual_cache[terrain_id] = cached
	return cached


## 1 グリッドに何を置くか:
## [0 KIND_*, 1 変換 (形なら足元の床の板), 2 色, 3 テクスチャの層, 4 文字, 5 文字の色, 6 文字の高さ,
##  7 タイルの番号 (無ければ -1), 8 形の部品 ([層のキー, 変換, 色, カスタムデータ] の配列), 9 箱・板のカスタムデータ]
func _compute_grid(i: int, use_forms: bool = true) -> Array:
	_glow_grids.erase(i)
	var visual := _terrain_visual(_terrain[i])
	var kind: int = visual[0]
	if kind == KIND_NONE:
		return [KIND_NONE, HIDDEN, Color.BLACK, 0, "", Color.BLACK, 0.0, -1, [], Color()]
	var tile := terrain_tile(i)
	if tile >= 0:
		return _compute_tiled_grid(i, visual, tile)
	var center := Vector3((i % _width) + 0.5, 0.0, (i / _width) + 0.5)
	if visual[8] != "" and use_forms:
		return _compute_form_grid(i, visual, center)
	var color := grid_color(visual[3], _flags[i], _blind)
	var glyph_color := grid_color(visual[6], _flags[i], _blind)
	if kind == KIND_BOX:
		return [KIND_BOX, Transform3D(visual[1], center + Vector3(0, float(visual[2]) / 2.0, 0)), color, visual[4], visual[5], glyph_color,
				float(visual[2]) + TERRAIN_GLYPH_HEIGHT, -1, [], _box_plane_custom(visual[4], -1, 0.0, 0)]
	if kind == KIND_GLYPH:
		return [KIND_GLYPH, HIDDEN, color, 0, visual[5], glyph_color, TERRAIN_GLYPH_HEIGHT, -1, [], Color()]
	return [KIND_PLANE, Transform3D(Basis(), center - Vector3(0, visual[7], 0)), color, visual[4], visual[5], glyph_color,
			TERRAIN_GLYPH_HEIGHT, -1, [], _box_plane_custom(visual[4], -1, visual[11], _neighbor_masks(i).z)]


## 形で描くグリッド (terrain_forms.gd)。足元の床の板と、形の部品を返す
func _compute_form_grid(i: int, visual: Array, center: Vector3) -> Array:
	var form: String = visual[8]
	var params: Dictionary = visual[9]
	var x := i % _width
	var y := i / _width
	var masks := _neighbor_masks(i)
	var ctx := _form_ctx
	ctx["pos"] = Vector2i(x, y)
	ctx["hash"] = VisualCatalog.position_hash(x, y, _dungeon_id)
	ctx["exposed"] = masks.x
	ctx["solid"] = masks.y
	ctx["open"] = masks.x
	ctx["height"] = visual[2]
	ctx["artificial"] = _artificial
	ctx["style"] = visual[18]
	var flags: int = _flags[i]
	var state := brightness_state(flags, _blind)
	var in_view := state < 2
	var main_custom := Color(float(visual[4]), 0.0, 0.0, float(params.get("streak", 0)) if form == "wall" else 0.0)
	if form == "liquid":
		main_custom = Color(float(visual[15]) if in_view else 0.0, 1.0 if bool(params.get("deep", false)) else 0.0,
				1.0 if str(params.get("liquid_kind", "")) == "lava" else 0.0, 0.0)
	var role_colors: Dictionary = visual[19]
	var layer_keys: Dictionary = visual[20]
	var parts: Array = []
	for part: Array in TerrainForms.place(form, params, ctx):
		var role: String = part[2]
		var layer_key: String = layer_keys.get(part[0], "")
		if layer_key == "":
			layer_key = part[0] + "|" + visual[17]
			layer_keys[part[0]] = layer_key
		var by_state: Array = role_colors.get(role, role_colors["main"])
		parts.append([layer_key, part[1], by_state[state], main_custom if role == "main" else Color()])
	if in_view and not visual[14].is_empty():
		_glow_grids[i] = visual[14]
	var ground := HIDDEN
	if TerrainForms.has_ground(form, params):
		ground = Transform3D(Basis(), center)
	var glyph_height := (float(visual[2]) if form == "wall" else 0.0) + TERRAIN_GLYPH_HEIGHT
	return [KIND_FORM, ground, visual[21][state], visual[12], visual[5], visual[22][state], glyph_height, -1, parts,
			_box_plane_custom(visual[12], -1, visual[11], masks.z)]


## 隣のグリッドの向きのビット: x = 知っていて壁としてつながらない (外に面した) 向き、y = 壁の向き、
## z = 違う地形と接する向き (床の境目をなじませる)。知らないグリッドはどれにも数えない (知らないことを形で漏らさない)
func _neighbor_masks(i: int) -> Vector3i:
	var x := i % _width
	var y := i / _width
	var exposed := 0
	var solid := 0
	var seam := 0
	var own := _terrain[i]
	for dir: Array in TerrainForms.DIRECTIONS:
		var nx: int = x + dir[1].x
		var ny: int = y + dir[1].y
		if nx < 0 or ny < 0 or nx >= _width or ny >= _height:
			continue
		var j := ny * _width + nx
		var terrain := _terrain[j]
		if (_flags[j] & GRID_KNOWN) == 0 or terrain < 0:
			continue
		if terrain != own:
			seam |= dir[0]
		if terrain >= _solid_lut.size():
			_solid_lut.resize(terrain + 1)
		if _solid_lut[terrain] == 0:
			_solid_lut[terrain] = 2 if _terrain_visual(terrain)[10] else 1
		if _solid_lut[terrain] == 2:
			solid |= dir[0]
		else:
			exposed |= dir[0]
	return Vector3i(exposed, solid, seam)


## タイルを貼る地形: 箱は箱のまま、それ以外 (板・文字で描く地形) は床の板にしてタイルを貼る。
## タイルが罠などの印も含むので、地形の文字は重ねない。明るさの段階もタイルが持つので色は掛けない。
## 形 (terrain_forms.gd) は使わず、定義の shape の箱・板で描く
func _compute_tiled_grid(i: int, visual: Array, tile: int) -> Array:
	var center := Vector3((i % _width) + 0.5, 0.0, (i / _width) + 0.5)
	if visual[0] == KIND_BOX:
		return [KIND_BOX, Transform3D(visual[1], center + Vector3(0, float(visual[2]) / 2.0, 0)), TILE_TERRAIN_COLOR, 0, "", Color.BLACK, 0.0, tile, [],
				_box_plane_custom(0, tile, 0.0, 0)]
	return [KIND_PLANE, Transform3D(Basis(), center - Vector3(0, visual[7], 0)), TILE_TERRAIN_COLOR, 0, "", Color.BLACK, 0.0, tile, [],
			_box_plane_custom(0, tile, 0.0, 0)]


## グリッドの地形のタイルの番号 (タイル表示中でない・タイルが無ければ -1)
func terrain_tile(i: int) -> int:
	if not _use_tiles or _tiles.size() < (i + 1) * 2:
		return -1
	return _tiles[i * 2]


## グリッドの床アイテムのタイルの番号 (タイル表示中でない・タイルが無ければ -1)
func item_tile(i: int) -> int:
	if not _use_tiles or _tiles.size() < (i + 1) * 2:
		return -1
	return _tiles[i * 2 + 1]


## 地形の文字のビルボードの高さ (床アイテムの文字より低くし、同じグリッドで重ならないようにする)
const TERRAIN_GLYPH_HEIGHT := 0.15


## 地形の文字のビルボードを立てる・外す (_compute_grid の結果に従う)
func _update_terrain_label(i: int, placed: Array) -> void:
	var glyph: String = placed[4]
	if glyph == "":
		if _terrain_labels.has(i):
			_terrain_labels[i].queue_free()
			_terrain_labels.erase(i)
		return
	var label: Label3D = _terrain_labels.get(i)
	if label == null:
		label = _make_glyph(glyph, placed[5], 0.6)
		_item_root.add_child(label)
		_terrain_labels[i] = label
	label.text = glyph
	label.modulate = placed[5]
	label.position = InputIntents.floor_to_world(Vector2i(i % _width, i / _width), 1.0, placed[6])


## 全体を作り直した後、まだ箱・板で描いているグリッドを形に描き直す (使ってよい時間 budget_usec まで)
func _upgrade_pending_forms(budget_usec: int) -> void:
	if _pending_pos >= _pending_forms.size():
		return
	var start := Time.get_ticks_usec()
	var touched := false
	while _pending_pos < _pending_forms.size():
		var i := _pending_forms[_pending_pos]
		_pending_pos += 1
		if i < _form_ready.size() and _form_ready[i] == 0:
			_update_grid(i)
			touched = true
		if budget_usec >= 0 and Time.get_ticks_usec() - start > budget_usec:
			break
	if _pending_pos >= _pending_forms.size():
		_pending_forms = PackedInt32Array()
		_pending_pos = 0
	if touched:
		_sync_glow_lights()


## まだ形に描き直していないグリッドを、すべて今すぐ描き直す (確認用・撮影用)
func flush_pending_forms() -> void:
	_upgrade_pending_forms(-1)


## 形に描き直していないグリッドの数 (確認用)
func pending_form_count() -> int:
	return _pending_forms.size() - _pending_pos


## 1 グリッドの地形と床アイテムを描き直す (差分用)
func _update_grid(i: int, use_forms: bool = true) -> void:
	if use_forms and i < _form_ready.size():
		_form_ready[i] = 1
	var placed := _compute_grid(i, use_forms)
	_grid_kind[i] = placed[0]
	var custom: Color = placed[9]
	var chunk := _chunk_of(i)
	var slot := _slot_in_chunk(i)
	var box_mm := _box_chunks[chunk]
	var plane_mm := _plane_chunks[chunk]
	if placed[0] == KIND_BOX:
		box_mm.set_instance_transform(slot, _to_chunk(placed[1], chunk))
		box_mm.set_instance_color(slot, placed[2])
		box_mm.set_instance_custom_data(slot, custom)
		plane_mm.set_instance_transform(slot, HIDDEN)
	elif placed[0] == KIND_PLANE or placed[0] == KIND_FORM:
		plane_mm.set_instance_transform(slot, _to_chunk(placed[1], chunk))
		plane_mm.set_instance_color(slot, placed[2])
		plane_mm.set_instance_custom_data(slot, custom)
		box_mm.set_instance_transform(slot, HIDDEN)
	else:
		box_mm.set_instance_transform(slot, HIDDEN)
		plane_mm.set_instance_transform(slot, HIDDEN)
	var keys: Array = []
	for part: Array in placed[8]:
		keys.append(part[0])
		var layer := _form_layer(part[0], chunk)
		if layer != null:
			layer.put(i, part[1], part[2], part[3])
	var previous: Array = _grid_parts[i] if i < _grid_parts.size() and _grid_parts[i] is Array else []
	for key in previous:
		var id := layer_id(key, chunk)
		if not keys.has(key) and _form_layers.has(id):
			_form_layers[id].remove(i)
	_grid_parts[i] = keys
	_update_terrain_label(i, placed)
	_update_item(i)


## 光る地形 (溶岩など) に光を置く: 視界内の光る地形のうち、プレイヤーに近いものから互いに離して選ぶ
func _sync_glow_lights() -> void:
	var candidates: Array = []
	for i: int in _glow_grids:
		var pos := Vector2i(i % _width, i / _width)
		candidates.append([pos.distance_squared_to(_player), pos, _glow_grids[i]])
	candidates.sort_custom(func(a: Array, b: Array) -> bool: return a[0] < b[0])
	var chosen: Array = []
	for candidate: Array in candidates:
		if chosen.size() >= MAX_GLOW_LIGHTS:
			break
		var near := false
		for other: Array in chosen:
			if Vector2(candidate[1]).distance_to(Vector2(other[1])) < GLOW_LIGHT_SPACING:
				near = true
				break
		if not near:
			chosen.append(candidate)
	while _glow_lights.size() < chosen.size():
		var light := _make_light(Color.WHITE)
		_world.add_child(light)
		_glow_lights.append(light)
	for n in _glow_lights.size():
		var light := _glow_lights[n]
		if n >= chosen.size():
			light.visible = false
			continue
		var definition: Dictionary = chosen[n][2]
		var pos: Vector2i = chosen[n][1]
		light.visible = true
		light.light_color = Color.html(definition["color"]) if definition.has("color") else Color(1.0, 0.6, 0.3)
		light.light_energy = float(definition.get("energy", 0.8))
		light.omni_range = float(definition.get("radius", 1)) + 1.5
		light.position = Vector3(pos.x + 0.5, 0.35, pos.y + 0.5)


## タイル表示中に symbols の代わりに使う床アイテムの文字と色 (色は端末の白)
const ITEM_TILE_FALLBACK_GLYPH := "&"
const ITEM_TILE_FALLBACK_COLOR := 1


## symbols の色・文字の組がタイルの行・列か (タイル表示中は両方の最上位ビットが立つ)
static func is_tile_symbol(color_byte: int, char_byte: int) -> bool:
	return (color_byte & 0x80) != 0 and (char_byte & 0x80) != 0


## 床アイテムの文字と色 (object_symbols のアイテム自身のシンボル)。
## 地図の前景 (symbols) は上に乗ったプレイヤーやクリーチャーの '@' 等になるので使わない。
## 分からない (幻覚中で上に誰かいる等) ときと、タイル表示中 (タイルの位置になる) は既定の文字にする
static func item_fallback_symbol(color_byte: int, char_byte: int) -> Array:
	if char_byte == 0 or is_tile_symbol(color_byte, char_byte):
		return [ITEM_TILE_FALLBACK_GLYPH, ITEM_TILE_FALLBACK_COLOR]
	return [char(char_byte), color_byte]


func _update_item(i: int) -> void:
	# 見つけた床アイテムは地形を知らないグリッドにも在りうる (感知など) ので、地形の既知は問わない
	var has_item := (_flags[i] & GRID_OBJECT) != 0
	if has_item:
		var fallback := item_fallback_symbol(_object_symbols[i * 2], _object_symbols[i * 2 + 1]) if _object_symbols.size() >= (i + 1) * 2 else item_fallback_symbol(0, 0)
		var item_visual := catalog.resolve_item(_tvals[i], fallback[0], fallback[1])
		var label: Node3D = _item_labels.get(i)
		if label == null:
			label = _make_item_token(item_visual["glyph"], item_visual["color"])
			_item_root.add_child(label)
			_item_labels[i] = label
		else:
			_set_token(label, item_visual["glyph"], item_visual["color"], ITEM_TOKEN_SCALE)
		_set_token_tile(label, item_tile(i), Color.WHITE, ITEM_TILE_SIZE)
		label.position = InputIntents.floor_to_world(Vector2i(i % _width, i / _width), 1.0, ITEM_TOKEN_HEIGHT)
	elif _item_labels.has(i):
		_item_labels[i].queue_free()
		_item_labels.erase(i)


## クリーチャーのビルボードを表示用 ID ごとに保つ。隣へ動いたものは滑らかに動かす
func _sync_creatures(creatures: Array) -> void:
	var seen := {}
	for c: Dictionary in creatures:
		var id: int = c["id"]
		seen[id] = true
		var visual := catalog.resolve_creature(c)
		var color: Color = visual["color"]
		var tint := Color.WHITE
		if (int(c["flags"]) & CREATURE_IN_VIEW) == 0:
			color = color.darkened(0.4)
			tint = UNSEEN_STANDEE_TINT
		var target := InputIntents.floor_to_world(Vector2i(c["x"], c["y"]))
		var label: Node3D = _creature_tokens.get(id)
		if label == null:
			label = _make_token(visual["glyph"], color, float(visual["scale"]))
			_creature_root.add_child(label)
			_creature_tokens[id] = label
			label.position = target
		else:
			_set_token(label, visual["glyph"], color, float(visual["scale"]))
			# 前の移動の途中なら止める (止めないと、テレポート後に古い行き先へ戻される)
			var previous: Tween = _creature_tweens.get(id)
			if previous != null:
				previous.kill()
				_creature_tweens.erase(id)
			if label.position.distance_to(target) <= 1.5 and is_inside_tree():
				var tween := create_tween()
				tween.tween_property(label, "position", target, MOVE_TWEEN_SEC)
				_creature_tweens[id] = tween
			else:
				label.position = target
		_set_token_tile(label, int(c.get("tile", -1)), tint, float(visual["scale"]))
		label.set_meta("in_view", (int(c["flags"]) & CREATURE_IN_VIEW) != 0)
	for id in _creature_tokens.keys():
		if not seen.has(id):
			var tween: Tween = _creature_tweens.get(id)
			if tween != null:
				tween.kill()
				_creature_tweens.erase(id)
			_creature_tokens[id].queue_free()
			_creature_tokens.erase(id)
	_sync_creature_lights(creatures)


## 光を持つ見えているモンスターに光を置く (上限 MAX_CREATURE_LIGHTS)
func _sync_creature_lights(creatures: Array) -> void:
	var lit := {}
	for c: Dictionary in creatures:
		var radius: int = c.get("light_radius", 0)
		if radius <= 0 or lit.size() >= MAX_CREATURE_LIGHTS:
			continue
		var id: int = c["id"]
		lit[id] = true
		var light: OmniLight3D = _creature_lights.get(id)
		if light == null:
			light = _make_light(Color(1.0, 0.9, 0.7))
			_world.add_child(light)
			_creature_lights[id] = light
		_place_light(light, Vector2i(c["x"], c["y"]), radius)
	for id in _creature_lights.keys():
		if not lit.has(id):
			_creature_lights[id].queue_free()
			_creature_lights.erase(id)


func _on_game_events(_events: Array) -> void:
	# 近接攻撃・ボルトの演出は今後の段で行う (#8805 など)
	pass


## カメラの位置: 注視点からの向き (縦・奥行きの比)。距離はこれに _camera_distance を掛ける
const CAMERA_OFFSET_DIR := Vector2(0.85, 0.55)


func _update_camera() -> void:
	var first_person := _is_first_person_view()
	_player_token.visible = not first_person
	if first_person:
		_sun.directional_shadow_max_distance = FIRST_PERSON_SHADOW_DISTANCE
		_camera.far = FIRST_PERSON_FAR
		_place_first_person_camera()
		return
	_camera.fov = OVERHEAD_FOV
	var player := InputIntents.floor_to_world(_player)
	var cursor := InputIntents.floor_to_world(_cursor)
	var focus := camera_focus(player, cursor, _cursor_shown)
	# カーソルを出している間は、プレイヤーとカーソルの両方が画面に収まるまで引く。
	# _camera_distance (利用者が決めた寄り具合) は変えないので、選び終えると元の寄り具合に戻る
	var distance := _camera_distance
	if _cursor_shown and size.y > 0.0:
		distance = targeting_camera_distance(_camera_distance, player, cursor, _camera_yaw, _camera.fov, size.x / size.y)
	# 平行光の影は画面に入る範囲だけ描く (影の地図の解像度を近くに集める)
	_sun.directional_shadow_max_distance = shadow_distance(distance)
	_camera.far = maxf(OVERHEAD_FAR_MIN, distance * OVERHEAD_FAR_PER_CAMERA_DISTANCE)
	var offset := Vector3(0, distance * CAMERA_OFFSET_DIR.x, distance * CAMERA_OFFSET_DIR.y).rotated(Vector3.UP, -_camera_yaw)
	_camera.position = focus + offset
	_camera.look_at(focus, Vector3.UP)
	_face_tokens_to_camera()



## 見下ろしの視点でカメラの距離から決める、平行光の影を描く距離
static func shadow_distance(camera_distance: float) -> float:
	return camera_distance * SHADOW_DISTANCE_PER_CAMERA_DISTANCE + SHADOW_DISTANCE_BASE


func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton:
		if event.button_index == MOUSE_BUTTON_MIDDLE:
			_dragging = event.pressed
			if not _dragging and _first_person:
				# 一人称の視点では向きを 8 方向に揃える (キーの方向を向きに合わせて直すため)
				_yaw_target = snap_yaw(_camera_yaw)
		elif event.pressed and event.shift_pressed and not _is_first_person_view() and (event.button_index == MOUSE_BUTTON_WHEEL_UP or event.button_index == MOUSE_BUTTON_WHEEL_DOWN):
			_camera_distance = clampf(_camera_distance + (-1.5 if event.button_index == MOUSE_BUTTON_WHEEL_UP else 1.5), 4.0, 60.0)
			_update_camera()
		elif event.pressed and (event.button_index == MOUSE_BUTTON_LEFT or event.button_index == MOUSE_BUTTON_RIGHT):
			var pos := pick_floor(event.position)
			if pos.x >= 0:
				if event.button_index == MOUSE_BUTTON_LEFT:
					game.travel_to(pos.x, pos.y)
				else:
					game.target_grid(pos.x, pos.y)
		accept_event()
	elif event is InputEventMouseMotion and _dragging:
		_camera_yaw += event.relative.x * 0.01
		_yaw_target = _camera_yaw
		_update_camera()
		accept_event()


## 画面上の点を床の高さ (y = 0) の平面に投影してフロアの座標を求める。外れたら (-1, -1)
## 選択で考える面の下げ幅の上限 (visuals.jsonc の sink はこれ以下にすること)
const MAX_PICK_SINK := 0.5


func pick_floor(screen_pos: Vector2) -> Vector2i:
	var from := _camera.project_ray_origin(screen_pos)
	var dir := _camera.project_ray_normal(screen_pos)
	if absf(dir.y) < 0.0001:
		return Vector2i(-1, -1)
	# 液体の板は sink だけ下げて置くので、高さ 0 との交点の周りで、各グリッドの面と交わる最初のグリッドを選ぶ
	var t_top := -from.y / dir.y
	var t_bottom := (-MAX_PICK_SINK - from.y) / dir.y
	if maxf(t_top, t_bottom) < 0:
		return Vector2i(-1, -1)
	var t_begin := maxf(minf(t_top, t_bottom), 0.0)
	var t_end := maxf(t_top, t_bottom)
	var horizontal := Vector2(dir.x, dir.z).length()
	var steps := 1
	if horizontal > 0.0001:
		steps = clampi(int(ceil((t_end - t_begin) * horizontal / 0.25)) + 1, 1, 64)
	var best := Vector2i(-1, -1)
	var best_t := INF
	var tried := {}
	for step in range(steps + 1):
		var cell := InputIntents.world_to_floor(from + dir * lerpf(t_begin, t_end, float(step) / float(steps)))
		for dy in range(-1, 2):
			for dx in range(-1, 2):
				var pos := cell + Vector2i(dx, dy)
				if tried.has(pos) or pos.x < 0 or pos.y < 0 or pos.x >= _width or pos.y >= _height:
					continue
				tried[pos] = true
				var t := (-grid_sink(pos.y * _width + pos.x) - from.y) / dir.y
				if t < 0 or t >= best_t or InputIntents.world_to_floor(from + dir * t) != pos:
					continue
				best = pos
				best_t = t
	return best


## グリッドの面の下げ幅 (板で描く地形の sink。それ以外は 0)
func grid_sink(i: int) -> float:
	if i < 0 or i >= _terrain.size():
		return 0.0
	var visual := _terrain_visual(_terrain[i])
	if visual[8] != "" and terrain_tile(i) < 0:
		return float(visual[7]) if visual[8] == "liquid" else 0.0
	if visual[0] != KIND_PLANE:
		return 0.0
	return float(visual[7])


## 平らな面で描くグリッドか (床の板・液体の水面・足元に床を敷く形。マウスでの選択の確認用)
func is_flat_surface(i: int) -> bool:
	if _grid_kind[i] == KIND_PLANE:
		return true
	if _grid_kind[i] != KIND_FORM:
		return false
	var visual := _terrain_visual(_terrain[i])
	return visual[8] == "liquid" or TerrainForms.has_ground(visual[8], visual[9])


## カメラの向き (input_intents.gd の rotate_direction に渡す)
func get_camera_yaw() -> float:
	return _camera_yaw


## 確認用の数 (箱・板として置いたグリッド、クリーチャー・床アイテムの立体の文字)
func count_instances() -> Dictionary:
	var boxes := 0
	var planes := 0
	var forms := 0
	for kind in _grid_kind:
		if kind == KIND_BOX:
			boxes += 1
		elif kind == KIND_PLANE:
			planes += 1
		elif kind == KIND_FORM:
			forms += 1
	var form_parts := 0
	var layer_keys := {}
	for id: String in _form_layers:
		var layer: FormLayer = _form_layers[id]
		form_parts += layer.count
		layer_keys[id.get_slice("@", 0)] = true
	var glow_lights := 0
	for light in _glow_lights:
		if light.visible:
			glow_lights += 1
	return {
		"boxes": boxes, "planes": planes, "forms": forms, "form_parts": form_parts, "form_layers": layer_keys.size(), "chunks": _box_chunks.size(), "glow_lights": glow_lights, "creatures": _creature_tokens.size(), "items": _item_labels.size(), "terrain_glyphs": _terrain_labels.size(),
		"player_light": _player_light.omni_range if _player_light.visible else 0.0, "creature_lights": _creature_lights.size(),
		"particles": _particles.amount if _particles != null and _particles.visible else 0,
		"fog": _environment.fog_density if _environment.fog_enabled else 0.0,
	}


# ---- 性能の確認 (#10051 の段階 6、tools/godot/perf-check.gd) ----

## 地形の範囲 (MultiMesh の節) の数・カメラに入る数・インスタンスの数・影を落とすものの数。
## カメラに入るかは節の AABB と視錐台で決めるので、描画しない headless でも測れる
func perf_stats() -> Dictionary:
	var planes := _camera.get_frustum()
	var chunks := 0
	var in_frustum := 0
	var instances := 0
	var instances_in_frustum := 0
	var form_layer_nodes := 0
	for child in _world.get_children():
		var node := child as MultiMeshInstance3D
		if node == null or node.multimesh == null or node == _path_mm_node():
			continue
		chunks += 1
		var mm := node.multimesh
		var used := mm.visible_instance_count if mm.visible_instance_count >= 0 else mm.instance_count
		instances += used
		if node.material_override != null:
			form_layer_nodes += 1
		# 描画しない headless では MultiMesh の AABB が空になるので、範囲の AABB (custom_aabb) が無ければ地図全体とみなす
		var box := mm.custom_aabb if mm.custom_aabb.has_volume() else node.get_aabb()
		if not box.has_volume():
			box = AABB(Vector3(0, -2, 0), Vector3(_width, 8, _height))
		else:
			box = node.global_transform * box
		if node.visible and used > 0 and aabb_in_frustum(box, planes):
			in_frustum += 1
			instances_in_frustum += used
	var shadow_casters := 0
	for token: Node3D in _creature_tokens.values() + _item_labels.values():
		for part in token.get_children():
			var geometry := part as GeometryInstance3D
			if geometry != null and geometry.visible and geometry.cast_shadow != GeometryInstance3D.SHADOW_CASTING_SETTING_OFF:
				shadow_casters += 1
	return {
		"width": _width, "height": _height, "chunks": chunks, "chunks_in_frustum": in_frustum,
		"instances": instances, "instances_in_frustum": instances_in_frustum, "form_layer_nodes": form_layer_nodes,
		"shadow_casters": shadow_casters,
	}


func _path_mm_node() -> Node:
	return null if _path_mm == null else _find_mm_node(_path_mm)


func _find_mm_node(mm: MultiMesh) -> Node:
	for child in _world.get_children():
		if child is MultiMeshInstance3D and child.multimesh == mm:
			return child
	return null


## AABB が視錐台 (Camera3D.get_frustum() の面。外側が正) に掛かるか
static func aabb_in_frustum(box: AABB, planes: Array) -> bool:
	for plane: Plane in planes:
		var outside := true
		for k in 8:
			if plane.distance_to(box.get_endpoint(k)) <= 0.0:
				outside = false
				break
		if outside:
			return false
	return true


# ---- ダンジョンの雰囲気 (#10051 の段階 5) ----

## いまのフロアと昼夜に合わせて、霧・環境光・平行光・空・パーティクルを当てる (変わったときだけ)
func _sync_atmosphere(daytime: bool) -> void:
	var scene := catalog.current_scene()
	var key := [scene, daytime]
	if key == _atmosphere_key:
		return
	_atmosphere_key = key
	_atmosphere = Atmosphere.resolve(catalog.definitions, scene, catalog.scene_traits(), daytime)
	Atmosphere.apply(_environment, _sun, _atmosphere)
	_sync_particles()


## パーティクルを作り直す (種類が変わった・切り替えたとき)
func _sync_particles() -> void:
	var name := str(_atmosphere.get("particles", "")) if _particles_enabled else ""
	if name == _particles_name and (_particles != null) == (name != ""):
		return
	_particles_name = name
	if _particles != null:
		_particles.queue_free()
		_particles = null
	var def := Atmosphere.resolve_particles(catalog.definitions, name)
	if def.is_empty():
		return
	_particles = Atmosphere.make_particles(def)
	# 木に入れた時点で先行生成 (preprocess) が走るので、先に出どころをプレイヤーの上に置く
	_place_particles()
	_world.add_child(_particles)


## パーティクルの出どころをプレイヤーの上に置く (出たものはワールドに残るので、歩いても流れない)
func _place_particles() -> void:
	if _particles != null:
		_particles.position = InputIntents.floor_to_world(_player) + Vector3(0, Atmosphere.PARTICLE_HEIGHT, 0)


## パーティクルを出すか (設定の「雰囲気のパーティクル」)
func set_particles_enabled(on: bool) -> void:
	_particles_enabled = on
	_sync_particles()


## いまの雰囲気 (確認用)
func current_atmosphere() -> Dictionary:
	return _atmosphere.duplicate()


# ---- ターゲットの選択・場所の指定のカーソルと射線 ----

## InputKind (src/io/input-context.h) の値
const INPUT_KIND_TARGET := 8
const INPUT_KIND_POINT := 9
## ScreenState の TARGETING
const SCREEN_TARGETING := 3
## 照準の輪の色: ターゲットの選択 / 場所の指定
const CURSOR_TARGET_COLOR := Color(1.0, 0.85, 0.2)
const CURSOR_POINT_COLOR := Color(0.35, 1.0, 0.5)
## 射線の印の色: 届く区間 / 見えているクリーチャーの位置 (ボルトはここで当たる) / その先 / 壁などで止まる位置
const PATH_COLOR := Color(1.0, 0.9, 0.35, 0.8)
const PATH_CREATURE_COLOR := Color(1.0, 0.45, 0.15, 0.95)
const PATH_BEYOND_COLOR := Color(0.75, 0.65, 0.4, 0.55)
const PATH_BLOCKED_COLOR := Color(1.0, 0.15, 0.15, 0.95)
## 射線の印の大きさ (グリッド = 1.0) と高さ (床の板・テクスチャより少し上)
const PATH_MARK_SIZE := 0.32
const MARKER_HEIGHT := 0.04
## 射線の印の上限 (ゲームの射程 MAX_RANGE より十分大きい)
const MAX_PATH_MARKS := 64

var _cursor := Vector2i.ZERO
var _cursor_shown := false
var _cursor_ring: MeshInstance3D
var _cursor_material: StandardMaterial3D
var _path_mm: MultiMesh
var _marker_time := 0.0


func _setup_target_markers() -> void:
	var torus := TorusMesh.new()
	torus.inner_radius = 0.34
	torus.outer_radius = 0.48
	torus.rings = 32
	torus.ring_segments = 8
	_cursor_material = StandardMaterial3D.new()
	_cursor_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	_cursor_material.albedo_color = CURSOR_TARGET_COLOR
	# 壁や床に埋もれないよう奥行きを無視して描く。文字のビルボード (優先度 0) より先に描き、
	# カーソルのマスにいるクリーチャーの文字を隠さない
	_cursor_material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_cursor_material.no_depth_test = true
	_cursor_material.render_priority = -1
	torus.surface_set_material(0, _cursor_material)
	_cursor_ring = MeshInstance3D.new()
	_cursor_ring.mesh = torus
	_cursor_ring.scale = Vector3(1.0, 0.25, 1.0)
	_cursor_ring.visible = false
	_world.add_child(_cursor_ring)

	var mark := PlaneMesh.new()
	mark.size = Vector2(PATH_MARK_SIZE, PATH_MARK_SIZE)
	var mark_material := StandardMaterial3D.new()
	mark_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mark_material.vertex_color_use_as_albedo = true
	mark_material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	mark_material.no_depth_test = true
	mark_material.render_priority = -1
	mark.surface_set_material(0, mark_material)
	_path_mm = MultiMesh.new()
	_path_mm.transform_format = MultiMesh.TRANSFORM_3D
	_path_mm.use_colors = true
	_path_mm.mesh = mark
	_path_mm.instance_count = MAX_PATH_MARKS
	_path_mm.visible_instance_count = 0
	var path_instance := MultiMeshInstance3D.new()
	path_instance.multimesh = _path_mm
	_world.add_child(path_instance)


func _on_screen_state_changed(state: Dictionary) -> void:
	apply_target_state(state)


## 画面の状態からカーソルと射線を置き直す (TARGETING でなければ隠す)
func apply_target_state(state: Dictionary) -> void:
	if _cursor_ring == null:
		return
	var targeting := int(state.get("state", 0)) == SCREEN_TARGETING and bool(state.get("has_cursor", false))
	_cursor_shown = targeting
	_cursor_ring.visible = targeting
	if not targeting:
		_path_mm.visible_instance_count = 0
		_update_camera()
		return
	_cursor = Vector2i(int(state["cursor_x"]), int(state["cursor_y"]))
	_cursor_material.albedo_color = CURSOR_POINT_COLOR if int(state.get("input_kind", -1)) == INPUT_KIND_POINT else CURSOR_TARGET_COLOR
	_cursor_ring.position = InputIntents.floor_to_world(_cursor, 1.0, MARKER_HEIGHT)

	var path: PackedInt32Array = state.get("target_path", PackedInt32Array())
	var count := mini(path.size() / 2, MAX_PATH_MARKS)
	var colors := target_path_colors(count, int(state.get("target_path_creature_index", -1)), bool(state.get("target_path_blocked", false)))
	for i in count:
		var pos := Vector2i(path[i * 2], path[i * 2 + 1])
		_path_mm.set_instance_transform(i, Transform3D(Basis(), InputIntents.floor_to_world(pos, 1.0, MARKER_HEIGHT)))
		_path_mm.set_instance_color(i, colors[i])
	_path_mm.visible_instance_count = count
	_update_camera()


## 射線の印の色。見えているクリーチャー (creature_index) までが届く区間で、その先は薄く描く。
## 記憶している壁などで止まる (blocked) なら最後の印を赤にする
static func target_path_colors(count: int, creature_index: int, blocked: bool) -> Array[Color]:
	var colors: Array[Color] = []
	for i in count:
		var color := PATH_COLOR
		if creature_index >= 0 and i == creature_index:
			color = PATH_CREATURE_COLOR
		elif creature_index >= 0 and i > creature_index:
			color = PATH_BEYOND_COLOR
		if blocked and i == count - 1:
			color = PATH_BLOCKED_COLOR
		colors.append(color)
	return colors


## ターゲットの選択中のカメラの距離: プレイヤーとカーソルの両方 (と周り TARGET_VIEW_MARGIN グリッド) が
## 画面に収まる距離と、利用者の距離 base の大きい方。注視点は両者の中間 (camera_focus)
const TARGET_VIEW_MARGIN := 1.5


static func targeting_camera_distance(base: float, player: Vector3, cursor: Vector3, yaw: float, fov_deg: float, aspect: float) -> float:
	# カメラから見た左右 (x) と奥行き (z) に直す
	var delta := (cursor - player).rotated(Vector3.UP, yaw)
	var half_x := absf(delta.x) * 0.5 + TARGET_VIEW_MARGIN
	var half_z := absf(delta.z) * 0.5 + TARGET_VIEW_MARGIN
	var pitch := atan2(CAMERA_OFFSET_DIR.x, CAMERA_OFFSET_DIR.y)
	var tan_v := tan(deg_to_rad(fov_deg) * 0.5)
	var tan_h := tan_v * maxf(aspect, 0.1)
	# 手前側の点はカメラに近く見える範囲が狭いので、近い側で収まる距離 (注視点からカメラまで) を求める
	var near := half_z * cos(pitch)
	var need := maxf(near + half_z * sin(pitch) / tan_v, near + half_x / tan_h)
	return maxf(base, need / CAMERA_OFFSET_DIR.length())


## カメラの注視点: カーソルを出している間はプレイヤーとカーソルの中間 (遠くのマスを選んでも画面に収まる)
static func camera_focus(player: Vector3, cursor: Vector3, cursor_shown: bool) -> Vector3:
	return (player + cursor) * 0.5 if cursor_shown else player


func _process(delta: float) -> void:
	_turn_toward_target(delta)
	_upgrade_pending_forms(FORM_UPGRADE_BUDGET_USEC)
	if _cursor_ring == null or not _cursor_ring.visible:
		return
	# 照準の輪をゆっくり回して脈打たせ、どこにあるか目に付くようにする
	_marker_time += delta
	_cursor_ring.rotation.y = _marker_time * 1.5
	var pulse := 1.0 + 0.12 * sin(_marker_time * 6.0)
	_cursor_ring.scale = Vector3(pulse, 0.25, pulse)


## 確認用: 照準の輪と射線の印の状態
func get_target_markers() -> Dictionary:
	return {
		"cursor_shown": _cursor_ring != null and _cursor_ring.visible,
		"cursor": _cursor,
		"path_marks": _path_mm.visible_instance_count if _path_mm else 0,
	}


# ---- FPS モード (一人称の視点、#8805) ----

## 見下ろしの視点・一人称の視点の視野角
const OVERHEAD_FOV := 50.0
const FIRST_PERSON_FOV := 75.0
## 目の高さ (壁の高さ 1.0 より低く、クリーチャーの文字の真ん中あたり)
const EYE_HEIGHT := 0.55
## グリッドの中心からどれだけ後ろに立つか (足元の床と隣のマスが目に入るように)
const EYE_BACK_OFFSET := 0.35
## 見下ろす角度 (度)。少し下を向けて、足元の床アイテムも見えるようにする
const FIRST_PERSON_PITCH_DEG := 8.0
## 向きを変えるときの速さ (1 秒あたりに残りの角度の何割を詰めるか)
const TURN_SPEED := 12.0

var _first_person := false
var _yaw_target := 0.0


## FPS モードにする・戻す。入るときは向きを 8 方向に揃える
func set_first_person(on: bool) -> void:
	if on == _first_person:
		return
	_first_person = on
	if on:
		_camera_yaw = snap_yaw(_camera_yaw)
	_yaw_target = _camera_yaw
	_update_camera()


func is_first_person() -> bool:
	return _first_person


## 一人称の視点で描いているか (FPS モードでも、カーソルを出している間は見下ろしの視点に戻す)
func _is_first_person_view() -> bool:
	return _first_person and not _cursor_shown


## 向きを 45 度 x steps 回す (正で時計回り = 右)
func turn(steps: int) -> void:
	_yaw_target = snap_yaw(_yaw_target) + steps * PI / 4.0


## 角度を最も近い 45 度の倍数に揃える
static func snap_yaw(yaw: float) -> float:
	return round(yaw / (PI / 4.0)) * (PI / 4.0)


## 一人称の視点で、画面上の方向 (テンキー配置。8 = 前) をゲームの方向に直す。
## 回っている途中でも、向かう先の向きで決める
func first_person_direction(screen_dir: int) -> int:
	return InputIntents.rotate_direction(screen_dir, _yaw_target)


## 向き yaw (北が 0、時計回りが正) の前方の単位ベクトル (床と平行)
static func forward_vector(yaw: float) -> Vector3:
	return Vector3(0, 0, -1).rotated(Vector3.UP, -yaw)


func _place_first_person_camera() -> void:
	_camera.fov = FIRST_PERSON_FOV
	var forward := forward_vector(_camera_yaw)
	var eye := InputIntents.floor_to_world(_player, 1.0, EYE_HEIGHT) - forward * EYE_BACK_OFFSET
	_camera.position = eye
	var look := eye + forward * 4.0 - Vector3(0, 4.0 * tan(deg_to_rad(FIRST_PERSON_PITCH_DEG)), 0)
	_camera.look_at(look, Vector3.UP)
	_face_tokens_to_camera()


func _turn_toward_target(delta: float) -> void:
	if _dragging or is_equal_approx(_camera_yaw, _yaw_target):
		return
	var rest := _yaw_target - _camera_yaw
	if absf(rest) < 0.002:
		_camera_yaw = _yaw_target
	else:
		_camera_yaw += rest * minf(1.0, TURN_SPEED * delta)
	_update_camera()
