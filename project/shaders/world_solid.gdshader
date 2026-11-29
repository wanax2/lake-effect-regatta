// Plain coloured structures: breakwater rock, pier decks and quays, roads and bridges, landmarks, rocks, docks.
// Flat-shaded from the surface (two-sided meshes are fine); `rocky` breaks the surface into armour stone.
shader_type spatial;
render_mode cull_disabled;
uniform sampler2D detail : repeat_enable, filter_linear_mipmap;
uniform sampler2D detail_n : hint_normal, repeat_enable, filter_linear_mipmap;
uniform float rocky = 0.0;
uniform float roughness = 0.85;
uniform float smooth_normals = 0.0;     // 1: use the mesh normals (round towers, boulders)
uniform float wetline = 1.0;            // darken just above the water
varying vec3 v_world;

// (far away a triangle can be smaller than the precision of the screen-space derivatives: a zero cross product must not become NaN,
// which the glow pass would spread into a white blob)
vec3 safe_dir(vec3 v, vec3 fallback) { float l = dot(v, v); return l > 1e-24 ? v * inversesqrt(l) : fallback; }
void vertex() { v_world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz; }

void fragment() {
	vec3 ns0 = safe_dir(NORMAL, vec3(0.0, 0.0, 1.0));
	vec3 nv = safe_dir(cross(dFdx(VERTEX), dFdy(VERTEX)), ns0);
	if (dot(nv, VERTEX) > 0.0) nv = -nv;
	vec3 ns = ns0; if (dot(ns, VERTEX) > 0.0) ns = -ns;
	nv = safe_dir(mix(nv, ns, smooth_normals), ns);
	vec3 nw = (INV_VIEW_MATRIX * vec4(nv, 0.0)).xyz;
	vec3 aw = abs(nw);
	vec2 uv = aw.y > 0.6 ? v_world.xz : (aw.x > aw.z ? v_world.zy : v_world.xy);
	float n1 = texture(detail, uv * 0.19).r, n2 = texture(detail, uv * 0.031 + 0.4).r;
	vec3 c = pow(max(COLOR.rgb, vec3(0.0)), vec3(2.2)) * (0.80 + 0.40 * n1) * (0.9 + 0.2 * n2);
	if (rocky > 0.0) {
		// armour stone: a jumble of separate blocks (nearest-stone cells), each with its own tone and its own tilt,
		// dark in the gaps between them
		vec2 q = uv * 0.78 + (vec2(n1, n2) - 0.5) * 0.5;
		vec2 cell = floor(q), fq = fract(q);
		float d1 = 9.0, d2 = 9.0; vec2 near_id = vec2(0.0), near_off = vec2(0.0);
		for (int yy = -1; yy <= 1; yy++) for (int xx = -1; xx <= 1; xx++) {
			vec2 o = vec2(float(xx), float(yy)); vec2 id2 = cell + o;
			vec2 h = fract(sin(vec2(dot(id2, vec2(127.1, 311.7)), dot(id2, vec2(269.5, 183.3)))) * 43758.5453);
			vec2 r = o + 0.15 + 0.7 * h - fq; float dd = dot(r, r);
			if (dd < d1) { d2 = d1; d1 = dd; near_id = id2; near_off = r; } else if (dd < d2) d2 = dd;
		}
		float gap = sqrt(d2) - sqrt(d1);                                 // 0 in the joint between two stones
		float joint = smoothstep(0.02, 0.16, gap + (n1 - 0.5) * 0.06);
		float tone = fract(sin(dot(near_id, vec2(12.9898, 78.233))) * 43758.5453);
		float tint = fract(tone * 7.31);
		c *= mix(1.0, (0.30 + 0.70 * joint) * (0.74 + 0.46 * tone), rocky);
		c = mix(c, c * vec3(1.06, 1.0, 0.90), rocky * step(0.6, tint) * 0.6);         // some blocks are warmer stone
		vec2 dn = texture(detail_n, uv * 0.6).xy * 2.0 - 1.0;
		vec3 t1 = normalize(cross(nw, abs(nw.y) > 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0))), t2 = cross(nw, t1);
		// each block is a little dome leaning its own way
		vec2 lean = (vec2(tone, tint) - 0.5) * 0.7 - near_off * 0.9 * (1.0 - joint * 0.5);
		nw = safe_dir(nw + (t1 * (dn.x * 0.35 + lean.x) + t2 * (dn.y * 0.35 + lean.y)) * 0.6 * rocky, nw);
		nv = safe_dir((VIEW_MATRIX * vec4(nw, 0.0)).xyz, nv);
	}
	float wet = (1.0 - smoothstep(0.1, 0.7, v_world.y)) * wetline;
	c *= 1.0 - 0.45 * wet;
	// weed and slime below the waterline
	c = mix(c, vec3(0.10, 0.13, 0.08), smoothstep(0.05, -0.6, v_world.y) * 0.6 * wetline);
	NORMAL = nv;
	ALBEDO = c;
	ROUGHNESS = mix(roughness, 0.4, wet * 0.7);
	SPECULAR = 0.3;
}
