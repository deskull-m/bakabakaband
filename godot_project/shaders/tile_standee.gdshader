// 3D の地図ビューのクリーチャー・プレイヤーの立像と床アイテム (dungeon_view_3d.gd) 用
//
// Original32 のタイル 1 枚を板に貼る。タイルの番号は板ごとの instance uniform (tile_index) で選ぶので、
// 材質は全ての板で 1 つを共有する。透過色 (マゼンタ) だった画素は透明 (アルファ 0) なので切り抜き、
// 切り抜いた形のまま影を落とす
shader_type spatial;
render_mode cull_disabled;

uniform sampler2DArray tile_atlas : source_color, filter_nearest;
uniform int tile_columns = 16;
uniform int tile_page_rows = 256;
/// 暗い所でも姿が沈まないよう、色の一部を自己発光させる
uniform float emission = 0.35;

instance uniform int tile_index = 0;
instance uniform vec4 tint : source_color = vec4(1.0);

void fragment() {
	int row = tile_index / tile_columns;
	int column = tile_index - row * tile_columns;
	int page = row / tile_page_rows;
	int page_row = row - page * tile_page_rows;
	vec2 inner = clamp(UV, vec2(0.5 / 32.0), vec2(1.0 - 0.5 / 32.0));
	vec2 atlas_uv = vec2((float(column) + inner.x) / float(tile_columns), (float(page_row) + inner.y) / float(tile_page_rows));
	vec4 c = texture(tile_atlas, vec3(atlas_uv, float(page)));
	ALBEDO = c.rgb * tint.rgb;
	EMISSION = c.rgb * tint.rgb * emission;
	ALPHA = c.a;
	ALPHA_SCISSOR_THRESHOLD = 0.5;
	ROUGHNESS = 0.8;
}
