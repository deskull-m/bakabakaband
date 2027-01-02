extends RefCounted

## ダンジョンの雰囲気 (#10051 の段階 5): 霧・環境光・平行光・空・パーティクル
##
## data/visuals.jsonc の "atmosphere" 節から、いまのフロアの雰囲気を決める。後に見たものほど優先する。
##   1. 既定値 (DEFAULTS)
##   2. atmosphere.default
##   3. atmosphere.by_trait[ダンジョンのフラグ] (ダンジョンの階だけ。フラグは get_dungeon_catalog() の traits の順)
##   4. atmosphere.by_dungeon[ダンジョンのタグ] (ダンジョンの階) / atmosphere.by_floor_kind[フロアの種類] (街・荒野など)
## どの段の定義も "day" / "night" を持てば、昼・夜に合わせてその中身を重ねる (街・荒野の空)。
##
## 1 件の項目:
##   background: 背景の色 ("#rrggbb")。sky: true なら空 (sky_top / sky_horizon の色) を描く
##   ambient: 環境光の明るさ (0〜1)。ambient_color: 環境光の色
##   sun: 平行光の強さ。sun_color: 平行光の色
##   fog_density: 霧の濃さ (0 で霧なし)。fog_color: 霧の色
##   particles: パーティクルの種類の名前 (atmosphere.particle_types の鍵、"" で無し)
##
## 見え方の判定 (視界・明るさの段階) はゲーム側の値に従ったまま変えない。雰囲気は色合いと見通しだけを変える。

const DEFAULTS := {
	"background": "#000000",
	"sky": false,
	"sky_top": "#3a64b0",
	"sky_horizon": "#a0bcd8",
	"ambient": 0.38,
	"ambient_color": "#ffffff",
	"sun": 0.7,
	"sun_color": "#ffffff",
	"fog_density": 0.0,
	"fog_color": "#000000",
	"particles": "",
}

## パーティクルの種類の既定値 (atmosphere.particle_types の 1 件に重ねる)
const PARTICLE_DEFAULTS := {
	"color": "#ffffff",
	"amount": 160,
	"lifetime": 6.0,
	"size": 0.06,
	"direction": "down", ## "down" (降る) / "up" (昇る) / "float" (漂う)
	"speed": 0.6,
	"spread": 0.3, ## 向きのばらつき (0〜1)
	"emission": 0.0, ## 自己発光の強さ (火の粉など)
	"additive": false, ## 加算で重ねる (光るもの)
}

## パーティクルを出す箱の半分の大きさ (プレイヤーを中心に、グリッド = 1.0)
const PARTICLE_BOX := Vector3(14.0, 4.0, 14.0)
## 箱の中心の高さ
const PARTICLE_HEIGHT := 3.0


## いまのフロアの雰囲気を決める
## scene: visual_catalog.gd の場面 ([節の名前, キー])、traits: ダンジョンのフラグの名前の配列
static func resolve(definitions: Dictionary, scene: Array, traits: Array, daytime: bool) -> Dictionary:
	var section: Dictionary = definitions.get("atmosphere", {}) if definitions.get("atmosphere") is Dictionary else {}
	var result := DEFAULTS.duplicate()
	_merge(result, section.get("default", {}), daytime)
	if scene.size() >= 2 and scene[0] == "by_dungeon":
		var by_trait: Dictionary = section.get("by_trait", {}) if section.get("by_trait") is Dictionary else {}
		for trait_name in traits:
			_merge(result, by_trait.get(str(trait_name), {}), daytime)
	if scene.size() >= 2 and scene[0] != "":
		var by_scene: Dictionary = section.get(scene[0], {}) if section.get(scene[0]) is Dictionary else {}
		_merge(result, by_scene.get(scene[1], {}), daytime)
	return result


static func _merge(result: Dictionary, entry: Variant, daytime: bool) -> void:
	if not (entry is Dictionary):
		return
	for key: String in entry:
		if key != "day" and key != "night":
			result[key] = entry[key]
	var period: Variant = entry.get("day" if daytime else "night")
	if period is Dictionary:
		for key: String in period:
			if key != "day" and key != "night":
				result[key] = period[key]


## パーティクルの種類を決める (無ければ空の辞書)
static func resolve_particles(definitions: Dictionary, name: String) -> Dictionary:
	if name == "":
		return {}
	var section: Dictionary = definitions.get("atmosphere", {}) if definitions.get("atmosphere") is Dictionary else {}
	var types: Dictionary = section.get("particle_types", {}) if section.get("particle_types") is Dictionary else {}
	if not (types.get(name) is Dictionary):
		push_warning("atmosphere particle type not found: " + name)
		return {}
	var result := PARTICLE_DEFAULTS.duplicate()
	result.merge(types[name], true)
	return result


static func color_of(value: Variant, fallback: Color) -> Color:
	if value is Color:
		return value
	if value is String and Color.html_is_valid(value):
		return Color.html(value)
	return fallback


## 環境と平行光に雰囲気を当てる
static func apply(env: Environment, sun: DirectionalLight3D, atmosphere: Dictionary) -> void:
	var background := color_of(atmosphere.get("background"), Color.BLACK)
	if atmosphere.get("sky", false):
		var sky_material := ProceduralSkyMaterial.new()
		sky_material.sky_top_color = color_of(atmosphere.get("sky_top"), Color(0.23, 0.39, 0.69))
		sky_material.sky_horizon_color = color_of(atmosphere.get("sky_horizon"), Color(0.63, 0.74, 0.85))
		sky_material.ground_horizon_color = sky_material.sky_horizon_color
		sky_material.ground_bottom_color = background
		var sky := Sky.new()
		sky.sky_material = sky_material
		env.sky = sky
		env.background_mode = Environment.BG_SKY
	else:
		env.sky = null
		env.background_mode = Environment.BG_COLOR
	env.background_color = background
	# 環境光は色で与える (空から取ると見え方の段階が空の色に引きずられる)
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	var ambient := float(atmosphere.get("ambient", DEFAULTS["ambient"]))
	var ambient_color := color_of(atmosphere.get("ambient_color"), Color.WHITE)
	env.ambient_light_color = Color(ambient_color.r * ambient, ambient_color.g * ambient, ambient_color.b * ambient)
	var fog_density := float(atmosphere.get("fog_density", 0.0))
	env.fog_enabled = fog_density > 0.0
	env.fog_mode = Environment.FOG_MODE_EXPONENTIAL
	env.fog_density = fog_density
	env.fog_light_color = color_of(atmosphere.get("fog_color"), Color.BLACK)
	env.fog_light_energy = 1.0
	env.fog_sky_affect = 0.0
	sun.light_energy = float(atmosphere.get("sun", DEFAULTS["sun"]))
	sun.light_color = color_of(atmosphere.get("sun_color"), Color.WHITE)


## パーティクルを作る (プレイヤーの周りの箱から出し、ワールド座標に残す)
static func make_particles(def: Dictionary) -> CPUParticles3D:
	var particles := CPUParticles3D.new()
	particles.name = "AtmosphereParticles"
	particles.amount = maxi(1, int(def.get("amount", 160)))
	particles.lifetime = maxf(0.1, float(def.get("lifetime", 6.0)))
	particles.preprocess = particles.lifetime
	particles.local_coords = false
	particles.emission_shape = CPUParticles3D.EMISSION_SHAPE_BOX
	particles.emission_box_extents = PARTICLE_BOX
	var speed := float(def.get("speed", 0.6))
	var spread := clampf(float(def.get("spread", 0.3)), 0.0, 1.0)
	match str(def.get("direction", "down")):
		"up":
			particles.direction = Vector3.UP
		"float":
			particles.direction = Vector3(1, 0.2, 0.5)
			spread = maxf(spread, 0.8)
		_:
			particles.direction = Vector3.DOWN
	particles.spread = spread * 180.0
	particles.gravity = Vector3.ZERO
	particles.initial_velocity_min = speed * 0.6
	particles.initial_velocity_max = speed * 1.2
	var size := float(def.get("size", 0.06))
	particles.scale_amount_min = 0.6
	particles.scale_amount_max = 1.4
	var quad := QuadMesh.new()
	quad.size = Vector2(size, size)
	var material := StandardMaterial3D.new()
	material.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.vertex_color_use_as_albedo = true
	material.albedo_color = color_of(def.get("color"), Color.WHITE)
	material.albedo_texture = _soft_dot_texture()
	if def.get("additive", false):
		material.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	var emission := float(def.get("emission", 0.0))
	if emission > 0.0:
		material.emission_enabled = true
		material.emission = material.albedo_color
		material.emission_energy_multiplier = emission
	quad.material = material
	particles.mesh = quad
	# 出てすぐ・消える直前は薄くする
	var fade := Gradient.new()
	fade.set_color(0, Color(1, 1, 1, 0))
	fade.set_color(1, Color(1, 1, 1, 0))
	fade.add_point(0.15, Color(1, 1, 1, 1))
	fade.add_point(0.85, Color(1, 1, 1, 1))
	particles.color_ramp = fade
	return particles


static var _dot: ImageTexture = null


## 縁のぼけた丸 (パーティクルの形)
static func _soft_dot_texture() -> ImageTexture:
	if _dot != null:
		return _dot
	var size := 16
	var image := Image.create(size, size, false, Image.FORMAT_RGBA8)
	var center := (size - 1) / 2.0
	for y in size:
		for x in size:
			var d := Vector2(x - center, y - center).length() / center
			image.set_pixel(x, y, Color(1, 1, 1, clampf(1.0 - d, 0.0, 1.0)))
	_dot = ImageTexture.create_from_image(image)
	return _dot
