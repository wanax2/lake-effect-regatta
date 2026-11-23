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
		// armour stone: cells of blocks with dark joints
		float n3 = texture(detail, uv * 0.07 + 0.2).r;
		vec2 q = uv * vec2(0.52, 0.71) + vec2(n3, n2) * 2.6; q.x += 0.5 * floor(q.y);        // staggered, wandering courses
		vec2 id = floor(q); vec2 f = fract(q) - 0.5;
		float joint = smoothstep(0.50, 0.33, max(abs(f.x), abs(f.y)) + (n1 - 0.5) * 0.25);
		float tone = fract(sin(dot(id, vec2(12.9898, 78.233))) * 43758.5453);
		c *= mix(1.0, (0.55 + 0.45 * joint) * (0.78 + 0.44 * tone), rocky);
		vec2 dn = texture(detail_n, uv * 0.6).xy * 2.0 - 1.0;
		vec3 t1 = normalize(cross(nw, abs(nw.y) > 0.9 ? vec3(1.0, 0.0, 0.0) : vec3(0.0, 1.0, 0.0))), t2 = cross(nw, t1);
		nw = safe_dir(nw + (t1 * dn.x + t2 * dn.y) * 0.55 * rocky, nw);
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
