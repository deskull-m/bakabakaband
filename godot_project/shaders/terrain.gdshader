// 3D の地図ビューの地形 (dungeon_view_3d.gd の MultiMesh) 用
//
// - テクスチャは Texture2DArray の 1 枚 (層) をインスタンスごとに選ぶ (INSTANCE_CUSTOM.r)。層 0 は無地
// - 色はインスタンスの色 (端末の地形の色 × 明るさの段階) をテクスチャに掛ける
// - UV はワールド座標から作る (1 グリッド = テクスチャ 1 枚)。箱の大きさ・高さに依らず模様の縮尺が揃い、
//   隣り合う壁の模様もつながる。上面・側面は法線で使い分ける
// - Original32 のタイルを使うときは INSTANCE_CUSTOM.g にタイルの番号 + 1 が入る (0 ならタイルなし)。
//   タイルは tile_atlas (画像を縦に分けた層の配列) から 1 グリッド = 1 枚で貼る
shader_type spatial;

uniform sampler2DArray terrain_textures : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2DArray tile_atlas : source_color, filter_nearest;
uniform int tile_columns = 16;
uniform int tile_page_rows = 256;

varying vec3 world_pos;
varying vec3 world_normal;
varying flat float layer;
varying flat float tile;

void vertex() {
	world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	world_normal = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz);
	layer = INSTANCE_CUSTOM.r;
	tile = INSTANCE_CUSTOM.g;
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

void fragment() {
	vec3 n = abs(world_normal);
	vec2 uv;
	if (n.y > 0.5) {
		uv = world_pos.xz;
	} else if (n.x > n.z) {
		uv = vec2(world_pos.z, -world_pos.y);
	} else {
		uv = vec2(world_pos.x, -world_pos.y);
	}
	vec3 tex;
	if (tile > 0.5) {
		tex = sample_tile(int(tile + 0.5) - 1, fract(uv));
	} else {
		tex = texture(terrain_textures, vec3(uv, layer)).rgb;
	}
	ALBEDO = COLOR.rgb * tex;
	ROUGHNESS = 0.9;
}
