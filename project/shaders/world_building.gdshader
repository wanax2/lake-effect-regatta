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
		// each building gets its own facade, chosen from its colour (every building has its own shade of it)
		float bid = hash21(floor(COLOR.rgb * 251.0).xy + floor(COLOR.b * 251.0) * 0.37);
		float tall = step(COLOR.r + 0.04, COLOR.b) * step(COLOR.r, 0.7);      // bluish = glassy tower
		// 0 punched windows (houses, flats), 1 ribbon windows (offices), 2 curtain wall (towers), 3 sheds (few, high windows)
		float style = tall > 0.5 ? 2.0 : (bid < 0.52 ? 0.0 : (bid < 0.84 ? 1.0 : 3.0));
		vec2 cellsz = style == 0.0 ? vec2(2.8 + bid * 0.9, 3.0) : (style == 1.0 ? vec2(1.6, 3.5) : (style == 2.0 ? vec2(1.5, 3.7) : vec2(6.0, 5.0)));
		vec2 g = vec2(u, v - 0.4) / cellsz;
		vec2 id = floor(g), f = fract(g);
		// the pane's half-size in cell units, and the frame round it
		vec2 half_w = style == 0.0 ? vec2(0.22 + bid * 0.06, 0.25) : (style == 1.0 ? vec2(0.47, 0.22) : (style == 2.0 ? vec2(0.47, 0.46) : vec2(0.30, 0.10)));
		float yc = style == 3.0 ? 0.80 : 0.55;
		vec2 aa = fwidth(g) * 1.2 + 0.01;
		vec2 d = abs(f - vec2(0.5, yc));
		float pane = smoothstep(half_w.x + aa.x, half_w.x - aa.x, d.x) * smoothstep(half_w.y + aa.y, half_w.y - aa.y, d.y);
		vec2 fr = half_w + vec2(0.035, 0.03) * vec2(cellsz.y / cellsz.x, 1.0);
		float frame = smoothstep(fr.x + aa.x, fr.x - aa.x, d.x) * smoothstep(fr.y + aa.y, fr.y - aa.y, d.y) - pane;
		// a sill under punched windows (and its shadow on the wall), the gaps between panes are the mullions
		float sill = style == 0.0 ? smoothstep(aa.y, 0.0, abs(f.y - (yc - fr.y - 0.012)) - 0.012) * step(d.x, fr.x + 0.03) : 0.0;
		float shade = style == 0.0 ? smoothstep(0.08, 0.0, (yc - fr.y - 0.02) - f.y) * step(f.y, yc - fr.y) * step(d.x, fr.x) : 0.0;
		float far_mix = smoothstep(0.25, 0.6, max(aa.x, aa.y));
		pane *= 1.0 - far_mix; frame *= 1.0 - far_mix; sill *= 1.0 - far_mix; shade *= 1.0 - far_mix;
		float cover = half_w.x * half_w.y * 4.0;
		float rnd = hash21(id + floor(dot(v_world.xz, vec2(0.013, 0.007))));
		float lit = step(rnd, lit_share) * night;
		// glass: dark, a touch of blue or green by building, and each pane catches the sky a little differently
		vec3 tint = mix(vec3(0.03, 0.045, 0.06), vec3(0.03, 0.06, 0.055), step(0.5, fract(bid * 7.0)));
		vec3 glass = tint * (0.8 + 0.6 * hash21(id + 1.3)) + vec3(0.04, 0.05, 0.06) * n1 * 0.6;
		if (style == 2.0) glass = mix(vec3(0.05, 0.09, 0.12), vec3(0.08, 0.12, 0.14), hash21(id + 2.2));
		// curtain walls and ribbon windows: a thin spandrel line at each floor slab
		float slab = style >= 1.0 && style < 3.0 ? smoothstep(aa.y, 0.0, abs(f.y - 0.04) - 0.03) * (1.0 - far_mix) : 0.0;
		vec3 frameCol = style == 2.0 ? vec3(0.16, 0.17, 0.18) : mix(vec3(0.82, 0.82, 0.80), base * 0.55, step(0.65, bid));
		vec3 warm = mix(vec3(1.0, 0.72, 0.38), vec3(0.85, 0.90, 1.0), step(0.8, hash21(id + 3.7)));
		// sheds: corrugated cladding, vertical ribs
		if (style == 3.0) c *= 0.9 + 0.1 * smoothstep(0.0, 1.0, abs(fract(u * 1.6) - 0.5) * 2.0) * (1.0 - far_mix);
		c = mix(c, frameCol, clamp(frame + sill, 0.0, 1.0));
		c *= 1.0 - 0.35 * shade;
		c = mix(c, base * 0.55, slab);
		c = mix(c, glass, pane);
		c = mix(c, mix(base, glass, cover * (style == 2.0 ? 0.9 : 0.8)), far_mix * 0.95);
		rough = mix(rough, mix(0.85, 0.3, cover), far_mix); spec = mix(spec, mix(0.3, 0.45, cover), far_mix);
		rough = mix(rough, 0.14, pane); spec = mix(spec, 0.42, pane);   // (glass shows a dim sky, not a mirror: windows read dark from the street)
		glow = warm * (pane * lit * (0.6 + 1.6 * hash21(id + 9.1)) + far_mix * night * lit_share * cover * 1.1 * step(hash21(id * 0.31 + 1.0), 0.75));
		// a darker course at the foot of each floor
		c *= 0.9 + 0.1 * smoothstep(0.0, 0.06, f.y);
	} else {
		c = base * (0.80 + 0.40 * n1);          // roof
		rough = 0.9;
	}
	ALBEDO = c;
	ROUGHNESS = rough;
	SPECULAR = spec;
	EMISSION = glow * 0.8;
}
