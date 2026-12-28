// 3D の地図ビューの半透明の地形 (ガラスの壁など)。alpha_value が不透明度で、縁ほど不透明にする
shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back;

#define TERRAIN_GLASS
#include "res://shaders/terrain_common.gdshaderinc"
