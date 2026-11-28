// Trees, shrubs and reeds close to the camera (MultiMesh). Vertex colour alpha = how much a vertex sways
// (0 = bark: the instance tint is ignored); rgb = shade baked into the crown x the instance's leaf colour.
shader_type spatial;
render_mode cull_disabled, diffuse_burley;
uniform sampler2D detail : repeat_enable, filter_linear_mipmap;
uniform vec2 wind_dir = vec2(0.0, 1.0);    // blowing towards
uniform float wind = 0.5;                  // 0 calm .. 1.5 gale
uniform float sim_time = 0.0;
uniform vec3 bark_col : source_color = vec3(0.26, 0.21, 0.17);
uniform float autumn = 0.0;
uniform float leaf_cut = 1.0;              // 0 = solid crowns (the low tier)
varying vec3 v_world;
varying float v_leaf;

// (far away a triangle can be smaller than the precision of the screen-space derivatives: a zero cross product must not become NaN,
// which the glow pass would spread into a white blob)
vec3 safe_dir(vec3 v, vec3 fallback) { float l = dot(v, v); return l > 1e-24 ? v * inversesqrt(l) : fallback; }
void vertex() {
	vec3 o = MODEL_MATRIX[3].xyz;
	float sway = COLOR.a;
	float ph = o.x * 0.37 + o.z * 0.23;
	float gustw = 0.6 + 0.4 * sin(sim_time * 0.45 + o.x * 0.011 + o.z * 0.017);
	float bend = (sin(sim_time * 1.15 + ph) * 0.5 + 0.55) * wind * gustw;
	float flutter = sin(sim_time * 4.3 + VERTEX.x * 2.1 + VERTEX.z * 1.7 + ph) * 0.05 * wind;
	vec3 wd = normalize(vec3(wind_dir.x, 0.0, wind_dir.y));
	vec3 local_w = normalize((inverse(MODEL_MATRIX) * vec4(wd, 0.0)).xyz);
	VERTEX += local_w * (bend * 0.018 * VERTEX.y * (0.3 + sway) + flutter * sway) + vec3(0.0, flutter * sway * 0.5, 0.0);
	v_world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_leaf = step(0.011, COLOR.a);
}

void fragment() {
	float n1 = texture(detail, v_world.xz * 0.35 + v_world.y * 0.21).r;
	float n2 = texture(detail, v_world.xy * 1.3 + v_world.z * 0.9).r;
	vec3 leaf = 0.66 * pow(max(COLOR.rgb, vec3(0.0)), vec3(2.2)) * (0.62 + 0.76 * n1) * (0.85 + 0.3 * n2);
	leaf = mix(vec3(dot(leaf, vec3(0.3, 0.6, 0.1))), leaf, 0.86);                           // summer leaves are a duller green than paint
	leaf = mix(leaf, leaf * vec3(1.18, 1.10, 0.7), smoothstep(0.62, 0.9, n1) * 0.4);      // sunlit new growth
	vec3 bark = bark_col * (0.7 + 0.6 * n2);
	ALBEDO = mix(bark, leaf, v_leaf);
	ROUGHNESS = mix(0.95, 0.78, v_leaf);
	SPECULAR = 0.25;
	BACKLIGHT = leaf * 0.35 * v_leaf;
	if (!FRONT_FACING) NORMAL = -NORMAL;
	// ragged leafy outline: where a foliage mass turns edge-on to the eye, gaps open between the leaves
	if (leaf_cut > 0.0 && v_leaf > 0.5) {
		float edge = 1.0 - abs(dot(normalize(NORMAL), normalize(VIEW)));
		float gaps = texture(detail, v_world.xz * 0.9 + v_world.y * 0.67).r * 0.6 + n2 * 0.4;
		if (gaps < (edge - 0.42) * 1.5 * leaf_cut) discard;
	}
}
