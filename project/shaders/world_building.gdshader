// Buildings from the map (and generated cottages). Flat-shaded from the surface itself, so any winding is fine.
// Walls get a grid of windows: dark glass by day, a share of them lit at night. Roofs and vertex alpha < 0.25 stay plain.
shader_type spatial;
render_mode cull_disabled;
uniform sampler2D detail : repeat_enable, filter_linear_mipmap;
uniform float night = 0.0;            // 0 day .. 1 night
uniform float lit_share = 0.26;       // of the windows, how many are lit at night
varying vec3 v_world;

// (far away a triangle can be smaller than the precision of the screen-space derivatives: a zero cross product must not become NaN,
// which the glow pass would spread into a white blob)
vec3 safe_dir(vec3 v, vec3 fallback) { float l = dot(v, v); return l > 1e-24 ? v * inversesqrt(l) : fallback; }
void vertex() { v_world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz; }

float hash21(vec2 p) { p = fract(p * vec2(123.34, 345.45)); p += dot(p, p + 34.345); return fract(p.x * p.y); }

void fragment() {
	vec3 nv = safe_dir(cross(dFdx(VERTEX), dFdy(VERTEX)), safe_dir(NORMAL, vec3(0.0, 0.0, 1.0)));
	if (dot(nv, VERTEX) > 0.0) nv = -nv;                       // face the viewer
	vec3 nw = safe_dir((INV_VIEW_MATRIX * vec4(nv, 0.0)).xyz, vec3(0.0, 1.0, 0.0));
	NORMAL = nv;
	float n1 = texture(detail, v_world.xz * 0.21 + v_world.y * 0.13).r;
	vec3 base = pow(max(COLOR.rgb, vec3(0.0)), vec3(2.2));
	// white paint in full sun burned out to blank paper: the brightest walls are held back, and each building is weathered a little differently
	float lum = dot(base, vec3(0.3, 0.6, 0.1));
	base *= mix(1.0, 0.66, smoothstep(0.30, 0.85, lum));
	float wall = step(abs(nw.y), 0.35) * step(0.25, COLOR.a);
	vec3 c = base * (0.86 + 0.28 * n1);
	float rough = 0.85, spec = 0.3;
	vec3 glow = vec3(0.0);
	if (wall > 0.5) {
		vec2 t = normalize(vec2(-nw.z, nw.x) + vec2(1e-5));
		float u = dot(v_world.xz, t), v = v_world.y;
		float tall = step(COLOR.r + 0.04, COLOR.b) * step(COLOR.r, 0.7);      // bluish = glassy tower: bigger panes
		vec2 cellsz = mix(vec2(2.9, 3.2), vec2(1.9, 3.6), tall);
		vec2 g = vec2(u, v - 0.6) / cellsz;
		vec2 id = floor(g), f = fract(g);
		vec2 half_w = mix(vec2(0.26, 0.24), vec2(0.44, 0.40), tall);
		vec2 aa = fwidth(g) * 1.2 + 0.01;
		float pane = smoothstep(half_w.x + aa.x, half_w.x - aa.x, abs(f.x - 0.5)) * smoothstep(half_w.y + aa.y, half_w.y - aa.y, abs(f.y - 0.52));
		pane *= 1.0 - smoothstep(0.25, 0.6, max(aa.x, aa.y));        // far away the grid dissolves into the wall colour
		float far_mix = smoothstep(0.25, 0.6, max(aa.x, aa.y));
		float cover = half_w.x * half_w.y * 4.0;
		float rnd = hash21(id + floor(dot(v_world.xz, vec2(0.013, 0.007))));
		float lit = step(rnd, lit_share) * night;
		vec3 glass = mix(vec3(0.035, 0.05, 0.065), vec3(0.10, 0.14, 0.18), n1 * 0.6);
		vec3 warm = mix(vec3(1.0, 0.72, 0.38), vec3(0.85, 0.90, 1.0), step(0.8, hash21(id + 3.7)));
		c = mix(c, glass, pane);
		c = mix(c, mix(base, glass, cover * 0.8), far_mix * 0.9);
		rough = mix(rough, 0.08, pane); spec = mix(spec, 0.7, pane);
		glow = warm * (pane * lit * (0.6 + 1.6 * hash21(id + 9.1)) + far_mix * night * lit_share * cover * 1.1 * step(hash21(id * 0.31 + 1.0), 0.75));
		// a darker course at the foot of the wall and under the eaves
		c *= 0.82 + 0.18 * smoothstep(0.0, 0.08, f.y) ;
	} else {
		c = base * (0.80 + 0.40 * n1);          // roof
		rough = 0.9;
	}
	ALBEDO = c;
	ROUGHNESS = rough;
	SPECULAR = spec;
	EMISSION = glow * 0.8;
}
