// Fog banks. A full-screen pass that walks each view ray through a low slab of fog whose thickness over the map
// is the simulation's own visibility field (LfxWorld.fog_field): banks drift with the wind, burn off inshore, and
// what you see is what the sim says you can see. Clear days cost one texture read.
shader_type spatial;
render_mode unshaded, depth_test_disabled, depth_draw_never, cull_disabled, skip_vertex_transform, fog_disabled, shadows_disabled;
uniform sampler2D depth_tex : hint_depth_texture, repeat_disable, filter_nearest;
uniform sampler2D field : repeat_disable, filter_linear;      // extinction per metre round field_center
uniform vec2 field_center = vec2(0.0);
uniform float field_size = 16000.0;
uniform float slab_top = 110.0;            // metres: the fog lies on the water
uniform vec3 fog_color = vec3(0.76, 0.79, 0.81);
uniform float strength = 0.0;              // 0 = no fog today (the pass is hidden)
uniform int steps = 12;

void vertex() { POSITION = vec4(VERTEX.xy, 1.0, 1.0); }

float sigma_at(vec3 p) {
	vec2 uv = (p.xz - field_center) / field_size + 0.5;
	float s = texture(field, clamp(uv, vec2(0.01), vec2(0.99))).r;
	float hgt = 1.0 - smoothstep(slab_top * 0.55, slab_top, p.y);
	return s * hgt;
}

void fragment() {
	float d = clamp(texture(depth_tex, SCREEN_UV).r, 0.0000002, 0.9999998);
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
	vec4 v = INV_PROJECTION_MATRIX * vec4(SCREEN_UV * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
#else
	vec4 v = INV_PROJECTION_MATRIX * vec4(SCREEN_UV * 2.0 - 1.0, d, 1.0);
#endif
	vec3 vp = v.xyz / v.w;
	float len = min(length(vp), 40000.0);
	vec3 ro = (INV_VIEW_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	vec3 rd = normalize((INV_VIEW_MATRIX * vec4(normalize(vp), 0.0)).xyz);
	// keep to the part of the ray that is above the water and inside the slab
	float t0 = 0.0, t1 = len;
	if (rd.y < -1e-4) t1 = min(t1, (0.0 - ro.y) / rd.y);              // the water surface stops it (the water is drawn after the depth was taken)
	if (ro.y > slab_top) { if (rd.y >= -1e-4) discard; t0 = (slab_top - ro.y) / rd.y; }
	else if (rd.y > 1e-4) t1 = min(t1, (slab_top - ro.y) / rd.y);
	if (t1 <= t0) discard;
	float tau = 0.0, seg = (t1 - t0) / float(steps);
	float jitter = fract(sin(dot(FRAGCOORD.xy, vec2(12.9898, 78.233))) * 43758.5453);
	// steps bunch up near the eye, where the fog changes what you can read
	for (int i = 0; i < steps; i++) {
		float a = (float(i) + jitter) / float(steps), b = (float(i) + 1.0) / float(steps);
		float ta = t0 + (t1 - t0) * a * a;
		float w = (t1 - t0) * (b * b - (float(i) / float(steps)) * (float(i) / float(steps)));
		tau += sigma_at(ro + rd * ta) * w;
	}
	float alpha = (1.0 - exp(-tau)) * strength;
	if (alpha < 0.003) discard;
	ALBEDO = fog_color;
	ALPHA = alpha;
	if (seg < 0.0) discard;
}
