// 3D の地図ビューの液体の水面 (#10051 段階 3)
//
// - インスタンスの色 = 液体の色 (端末の地形の色 × 明るさの段階)
// - INSTANCE_CUSTOM.r = 発光の強さ (溶岩など。視界の外では 0)、.g = 深さ (0 = 浅い / 1 = 深い)、
//   .b = 種類 (0 = 水などの流れる液体 / 1 = 溶岩)
// - 波・流れは TIME と座標から決まり、ゲームの乱数は使わない
shader_type spatial;

varying vec3 world_pos;
varying flat vec4 info;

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

float surface(vec2 p, float t, float lava) {
	float speed = mix(0.35, 0.06, lava);
	return noise3(vec3(p * 2.2, t * speed)) * 0.6 + noise3(vec3(p * 5.3 + 7.0, t * speed * 1.7)) * 0.4;
}

void vertex() {
	info = INSTANCE_CUSTOM;
	vec3 wp = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	float amplitude = mix(0.006, 0.014, info.g) * (1.0 - info.b * 0.7);
	VERTEX.y += sin(wp.x * 2.3 + TIME * 1.1) * cos(wp.z * 1.9 + TIME * 0.8) * amplitude;
	world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

void fragment() {
	float lava = info.b > 0.5 ? 1.0 : 0.0;
	vec2 p = world_pos.xz;
	float h = surface(p, TIME, lava);
	float e = 0.05;
	float hx = surface(p + vec2(e, 0.0), TIME, lava) - h;
	float hz = surface(p + vec2(0.0, e), TIME, lava) - h;
	float strength = mix(0.9, 0.35, lava);
	NORMAL_MAP = normalize(vec3(-hx / e * strength * 0.1 + 0.5, -hz / e * strength * 0.1 + 0.5, 1.0));
	vec3 base = COLOR.rgb;
	if (lava > 0.5) {
		// 溶岩: 冷えた殻 (暗い) と流れ (明るい) が混ざる
		float crust = smoothstep(0.45, 0.7, h);
		ALBEDO = mix(base, base * 0.18, crust);
		ROUGHNESS = mix(0.55, 0.95, crust);
		float flicker = 0.75 + 0.25 * noise3(vec3(p * 1.3, TIME * 0.9));
		EMISSION = base * info.r * (1.0 - crust * 0.85) * flicker;
	} else {
		// 深い液体は暗く濃く、浅い液体は明るく
		vec3 deep = base * 0.55;
		vec3 shallow = base * 1.05 + vec3(0.04);
		ALBEDO = mix(shallow, deep, info.g) * (0.92 + 0.16 * h);
		ROUGHNESS = 0.08;
		SPECULAR = 0.8;
		METALLIC = 0.1;
		EMISSION = base * info.r * (0.8 + 0.2 * h);
	}
}
