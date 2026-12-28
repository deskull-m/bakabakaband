// 3D の地図ビューの地形の共通部分 (terrain.gdshader / terrain_glass.gdshader が読む)
//
// - テクスチャは Texture2DArray の 1 枚 (層) をインスタンスごとに選ぶ (INSTANCE_CUSTOM.r)。層 0 は無地。
//   材質 (scripts/terrain_materials.gd) ごとにアルベド・法線・ORM (R = 遮蔽、G = 粗さ) の 3 枚が同じ層にある
// - 色はインスタンスの色 (端末の地形の色を材質の tint で寄せた色 × 明るさの段階) をテクスチャに掛ける
// - UV はワールド座標から作る (1 グリッド = テクスチャ texture_scale 枚)。箱の大きさ・高さに依らず模様の縮尺が揃い、
//   隣り合う壁の模様もつながる。x / y / z の 3 方向から投影して面の向きで混ぜる (トライプラナー) ので、
//   角を落とした壁・崩した岩肌の斜めの面でも模様が引き伸ばされない
// - 粗さは ORM の G と roughness_value (壁の作りの粗さ) の小さい方 (ガラス・氷は素材に依らず滑らか)
// - Original32 のタイルを使うときは INSTANCE_CUSTOM.g にタイルの番号 + 1 が入る (0 ならタイルなし)。
//   タイルは tile_atlas (画像を縦に分けた層の配列) から 1 グリッド = 1 枚で貼る
// - 床の板 (is_floor): INSTANCE_CUSTOM.b = 凹凸の大きさ、INSTANCE_CUSTOM.a = 違う地形と接する辺のビット
//   (北 1 / 東 2 / 南 4 / 西 8)。辺の近くを暗くして境目をなじませる。凹凸はグリッドの縁で 0 にして隣とつなぐ
// - 壁など (is_floor でない): jitter > 0 なら頂点を座標のノイズで横にずらし、岩肌のように崩す
//   (同じ座標の頂点は同じだけずれるので、隣の壁と継ぎ目は開かない)。INSTANCE_CUSTOM.a = 1 で鉱脈の筋、
//   2 で財宝入りの鉱脈 (筋がきらめく)
// - 見た目の変化はすべて座標から決まり、ゲームの乱数は使わない

uniform sampler2DArray terrain_textures : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2DArray terrain_normals : filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2DArray terrain_orm : filter_linear_mipmap_anisotropic, repeat_enable;
uniform float texture_scale = 1.0;
uniform float normal_scale = 1.0;
uniform float ao_strength = 0.6;
uniform sampler2DArray tile_atlas : source_color, filter_nearest;
uniform int tile_columns = 16;
uniform int tile_page_rows = 256;
uniform bool is_floor = false;
uniform float jitter = 0.0;
uniform float roughness_value = 0.9;
uniform float alpha_value = 1.0;

varying vec3 world_pos;
varying vec3 world_normal;
varying flat float layer;
varying flat float tile;
varying flat float extra;

float hash3(vec3 p) {
	p = fract(p * 0.3183099 + vec3(0.1, 0.2, 0.3));
	p *= 17.0;
	return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float noise3(vec3 p) {
	vec3 i = floor(p);
	vec3 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(mix(hash3(i), hash3(i + vec3(1, 0, 0)), f.x), mix(hash3(i + vec3(0, 1, 0)), hash3(i + vec3(1, 1, 0)), f.x), f.y),
			mix(mix(hash3(i + vec3(0, 0, 1)), hash3(i + vec3(1, 0, 1)), f.x), mix(hash3(i + vec3(0, 1, 1)), hash3(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}

void vertex() {
	layer = INSTANCE_CUSTOM.r;
	tile = INSTANCE_CUSTOM.g;
	extra = INSTANCE_CUSTOM.a;
	vec3 wp = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	if (is_floor && INSTANCE_CUSTOM.b > 0.0) {
		float edge = clamp(min(0.5 - abs(VERTEX.x), 0.5 - abs(VERTEX.z)) * 8.0, 0.0, 1.0);
		VERTEX.y += (noise3(vec3(wp.x * 3.1, 0.0, wp.z * 3.1)) - 0.5) * INSTANCE_CUSTOM.b * edge;
	}
	if (!is_floor && jitter > 0.0) {
		vec3 d = vec3(noise3(wp * 2.7) - 0.5, (noise3(wp * 2.7 + 31.0) - 0.5) * 0.4, noise3(wp * 2.7 + 17.0) - 0.5) * 2.0 * jitter;
		d *= smoothstep(0.0, 0.3, wp.y);
		VERTEX += inverse(mat3(MODEL_MATRIX)) * d;
	}
	world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	world_normal = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz);
}

// タイルの番号のタイルの中の uv (0〜1) の色。隣のタイルがにじまないよう端を半画素内側に寄せる
vec3 sample_tile(int index, vec2 uv) {
	int row = index / tile_columns;
	int column = index - row * tile_columns;
	int page = row / tile_page_rows;
	int page_row = row - page * tile_page_rows;
	vec2 inner = clamp(uv, vec2(0.5 / 32.0), vec2(1.0 - 0.5 / 32.0));
	vec2 atlas_uv = vec2((float(column) + inner.x) / float(tile_columns), (float(page_row) + inner.y) / float(tile_page_rows));
	return texture(tile_atlas, vec3(atlas_uv, float(page))).rgb;
}

// 違う地形と接する辺の近くの暗さ (1 = そのまま)
float seam_shade(vec2 local, int bits) {
	float wobble = (noise3(vec3(world_pos.x * 6.0, 0.0, world_pos.z * 6.0)) - 0.5) * 0.08;
	float d = 1.0;
	if ((bits & 1) != 0) d = min(d, local.y);
	if ((bits & 2) != 0) d = min(d, 1.0 - local.x);
	if ((bits & 4) != 0) d = min(d, 1.0 - local.y);
	if ((bits & 8) != 0) d = min(d, local.x);
	return mix(0.62, 1.0, smoothstep(0.0, 0.2, d + wobble));
}

// 3 方向の投影の重み (面の向きが近い投影ほど重く、斜めの面ほど混ざる)
vec3 triplanar_weights(vec3 n) {
	vec3 w = pow(abs(n), vec3(4.0));
	return w / max(w.x + w.y + w.z, 0.0001);
}

// 法線マップ (接空間、画像の上が +y) の xy を -1〜1 で読む
vec2 sample_normal_xy(vec2 uv) {
	return (texture(terrain_normals, vec3(uv, layer)).rg * 2.0 - 1.0) * normal_scale;
}

void fragment() {
	// 面の向き (崩した岩肌は頂点をずらした後の面の向き)。ワールド座標で扱う
	vec3 base_n = normalize(world_normal);
	if (!is_floor && jitter > 0.0) {
		vec3 faceted = normalize(cross(dFdx(VERTEX), dFdy(VERTEX)));
		faceted = dot(faceted, NORMAL) < 0.0 ? -faceted : faceted;
		base_n = normalize((INV_VIEW_MATRIX * vec4(faceted, 0.0)).xyz);
	}
	vec3 n = abs(base_n);
	vec2 uv;
	if (n.y > 0.5) {
		uv = world_pos.xz;
	} else if (n.x > n.z) {
		uv = vec2(world_pos.z, -world_pos.y);
	} else {
		uv = vec2(world_pos.x, -world_pos.y);
	}
	vec3 tex;
	vec3 shaded_n = base_n;
	float ao = 1.0;
	float map_roughness = 1.0;
	if (tile > 0.5) {
		tex = sample_tile(int(tile + 0.5) - 1, fract(uv));
	} else {
		// 投影ごとの uv: x 方向 = (z, -y)、y 方向 = (x, z)、z 方向 = (x, -y)。
		// 法線マップの x は uv の u の向き、y は画像の上 (= v の逆) の向きのワールドの方向に足す
		vec3 w = triplanar_weights(base_n);
		vec3 p = world_pos * texture_scale;
		vec2 uv_x = vec2(p.z, -p.y);
		vec2 uv_y = p.xz;
		vec2 uv_z = vec2(p.x, -p.y);
		tex = vec3(0.0);
		vec3 orm = vec3(0.0);
		vec3 bump = vec3(0.0);
		if (w.x > 0.01) {
			tex += texture(terrain_textures, vec3(uv_x, layer)).rgb * w.x;
			orm += texture(terrain_orm, vec3(uv_x, layer)).rgb * w.x;
			vec2 t = sample_normal_xy(uv_x);
			bump += (vec3(0.0, 0.0, 1.0) * t.x + vec3(0.0, 1.0, 0.0) * t.y) * w.x;
		}
		if (w.y > 0.01) {
			tex += texture(terrain_textures, vec3(uv_y, layer)).rgb * w.y;
			orm += texture(terrain_orm, vec3(uv_y, layer)).rgb * w.y;
			vec2 t = sample_normal_xy(uv_y);
			bump += (vec3(1.0, 0.0, 0.0) * t.x + vec3(0.0, 0.0, -1.0) * t.y) * w.y;
		}
		if (w.z > 0.01) {
			tex += texture(terrain_textures, vec3(uv_z, layer)).rgb * w.z;
			orm += texture(terrain_orm, vec3(uv_z, layer)).rgb * w.z;
			vec2 t = sample_normal_xy(uv_z);
			bump += (vec3(1.0, 0.0, 0.0) * t.x + vec3(0.0, 1.0, 0.0) * t.y) * w.z;
		}
		float total = max((w.x > 0.01 ? w.x : 0.0) + (w.y > 0.01 ? w.y : 0.0) + (w.z > 0.01 ? w.z : 0.0), 0.0001);
		tex /= total;
		orm /= total;
		// 面の向きに沿わない成分だけを足す (面に垂直な成分を除いてから足して正規化)
		bump -= base_n * dot(bump, base_n);
		shaded_n = normalize(base_n + bump / total);
		ao = orm.r;
		map_roughness = orm.g;
	}
	vec3 albedo = COLOR.rgb * tex * mix(1.0, ao, ao_strength);
	if (is_floor && extra > 0.5) {
		albedo *= seam_shade(fract(world_pos.xz), int(extra + 0.5));
	}
	if (!is_floor && extra > 0.5) {
		// 鉱脈の筋: 斜めの帯のノイズ
		float band = noise3(vec3(world_pos.x * 1.7 + world_pos.y * 2.3, world_pos.y * 5.0, world_pos.z * 1.7 - world_pos.y * 2.3));
		float streak = smoothstep(0.62, 0.72, band);
		albedo = mix(albedo, min(COLOR.rgb * 1.8 + vec3(0.15), vec3(1.0)), streak * 0.75);
		if (extra > 1.5) {
			float glint = step(0.93, hash3(floor(world_pos * 14.0))) * streak;
			EMISSION = vec3(1.0, 0.85, 0.4) * glint * 1.5;
		}
	}
	NORMAL = normalize((VIEW_MATRIX * vec4(shaded_n, 0.0)).xyz);
	ALBEDO = albedo;
	AO = ao;
	ROUGHNESS = min(map_roughness, roughness_value);
#ifdef TERRAIN_GLASS
	float fresnel = pow(1.0 - clamp(dot(NORMAL, VIEW), 0.0, 1.0), 3.0);
	ALPHA = clamp(alpha_value + fresnel * 0.4, 0.0, 1.0);
	SPECULAR = 0.9;
#endif
}
