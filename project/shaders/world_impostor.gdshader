// Trees further away: one camera-facing card each (MultiMesh), the species picked by the instance colour's alpha.
// The crown is drawn in the shader so the far woods keep a broken, leafy outline.
shader_type spatial;
render_mode cull_disabled, skip_vertex_transform, diffuse_burley;
uniform sampler2D detail : repeat_enable, filter_linear_mipmap;
uniform vec3 bark_col : source_color = vec3(0.26, 0.21, 0.17);
varying vec2 v_uv;
varying float v_kind;
varying float v_seed;
varying vec3 v_right;

// (far away a triangle can be smaller than the precision of the screen-space derivatives: a zero cross product must not become NaN,
// which the glow pass would spread into a white blob)
vec3 safe_dir(vec3 v, vec3 fallback) { float l = dot(v, v); return l > 1e-24 ? v * inversesqrt(l) : fallback; }
void vertex() {
	vec3 o = MODEL_MATRIX[3].xyz;
	float sx = length(MODEL_MATRIX[0].xyz), sy = length(MODEL_MATRIX[1].xyz);
	v_kind = floor(COLOR.a * 4.0);
	// card size per species: conifer, broadleaf, tall narrow, shrub
	vec2 size = v_kind < 0.5 ? vec2(8.6, 17.6) : v_kind < 1.5 ? vec2(13.0, 14.6) : v_kind < 2.5 ? vec2(8.2, 20.6) : vec2(6.6, 5.8);
	vec3 to_cam = CAMERA_POSITION_WORLD - o; to_cam.y = 0.0;
	vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), to_cam + vec3(1e-4, 0.0, 0.0)));
	vec3 wp = o + right * VERTEX.x * size.x * sx + vec3(0.0, VERTEX.y * size.y * sy - 0.4, 0.0);
	v_uv = vec2(VERTEX.x * 2.0, VERTEX.y);
	v_seed = fract(o.x * 0.173 + o.z * 0.317);
	v_right = (VIEW_MATRIX * vec4(right, 0.0)).xyz;
	VERTEX = (VIEW_MATRIX * vec4(wp, 1.0)).xyz;
	NORMAL = (VIEW_MATRIX * vec4(normalize(to_cam + vec3(0.0, 0.4, 0.0)), 0.0)).xyz;
}

void fragment() {
	vec2 u = v_uv;                      // x -1..1, y 0..1 from the ground up
	float n = texture(detail, u * vec2(0.9, 1.3) + v_seed * 7.0).r;
	float n2 = texture(detail, u * vec2(2.7, 3.1) + v_seed * 3.0).r;
	float edge = (n - 0.5) * 0.30 + (n2 - 0.5) * 0.14;
	float inside = 0.0, trunk = 0.0, bulge = 0.0;
	if (v_kind < 0.5) {            // conifer: stacked drooping tiers
		float t = clamp((u.y - 0.14) / 0.86, 0.0, 1.0);
		float w = (1.0 - t) * 0.92 * (0.80 + 0.20 * abs(fract(t * 6.5) - 0.5) * 2.0) + 0.03;
		inside = step(abs(u.x) + edge * 0.5, w) * step(0.14, u.y);
		trunk = step(abs(u.x), 0.045) * step(u.y, 0.2);
		bulge = clamp(abs(u.x) / max(w, 0.05), 0.0, 1.0);
	} else if (v_kind < 1.5) {     // broadleaf: a wide lumpy crown
		vec2 q = (u - vec2(0.0, 0.64)) / vec2(0.90, 0.35);
		float r = length(q) + edge * 1.5;
		inside = step(r, 1.0);
		trunk = step(abs(u.x), 0.05) * step(u.y, 0.4);
		bulge = clamp(r, 0.0, 1.0);
	} else if (v_kind < 2.5) {     // tall narrow crown
		vec2 q = (u - vec2(0.0, 0.62)) / vec2(0.70, 0.37);
		float r = length(q) + edge * 1.3;
		inside = step(r, 1.0);
		trunk = step(abs(u.x), 0.055) * step(u.y, 0.4);
		bulge = clamp(r, 0.0, 1.0);
	} else {                       // shrub
		vec2 q = (u - vec2(0.0, 0.52)) / vec2(0.88, 0.44);
		float r = length(q) + edge * 1.4;
		inside = step(r, 1.0);
		trunk = step(abs(u.x), 0.05) * step(u.y, 0.2);
		bulge = clamp(r, 0.0, 1.0);
	}
	if (inside + trunk < 0.5) discard;
	float ao = (0.62 + 0.38 * smoothstep(0.1, 0.95, u.y)) * (0.80 + 0.20 * bulge);
	vec3 leaf = 0.64 * pow(max(COLOR.rgb * ao, vec3(0.0)), vec3(2.2)) * (0.62 + 0.76 * n) * (0.88 + 0.24 * n2);
	leaf = mix(vec3(dot(leaf, vec3(0.3, 0.6, 0.1))), leaf, 0.86);
	ALBEDO = mix(bark_col, leaf, inside);
	ROUGHNESS = 0.85;
	SPECULAR = 0.2;
	BACKLIGHT = leaf * 0.25 * inside;
	// round the card: the normal swings from one side to the other and tips up towards the top
	vec3 up_v = (VIEW_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).xyz;
	NORMAL = safe_dir(NORMAL + v_right * u.x * 0.9 + up_v * (u.y - 0.45) * 0.9, vec3(0.0, 0.0, 1.0));
}
