// Navigation light seen from the water: a small bright core with a soft halo, always facing the camera,
// flashing with its period (instance parameters), and holding a few pixels of size however far away it is.
shader_type spatial;
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, skip_vertex_transform, fog_disabled;
instance uniform vec3 tint : source_color = vec3(1.0, 0.95, 0.8);
instance uniform float period = 0.0;      // seconds; 0 = fixed light
instance uniform float phase = 0.0;
instance uniform float strength = 1.0;
uniform float sim_time = 0.0;
uniform float visible = 0.0;              // 0 by day .. 1 at night / in fog
varying float v_on;

void vertex() {
	vec3 o = (MODELVIEW_MATRIX * vec4(0.0, 0.0, 0.0, 1.0)).xyz;
	float d = max(-o.z, 1.0);
	float size = max(5.0 * strength, d * 0.011);          // metres across; never less than a few pixels
	VERTEX = o + vec3(VERTEX.xy * size, 0.0);
	float t = period > 0.01 ? fract((sim_time + phase) / period) : 0.0;
	v_on = period > 0.01 ? smoothstep(0.0, 0.04, t) * (1.0 - smoothstep(0.16, 0.24, t)) + 0.04 : 1.0;
	v_on *= visible * clamp(9000.0 / d, 0.15, 1.0);
}

void fragment() {
	vec2 q = UV * 2.0 - 1.0;
	float r = length(q);
	float core = smoothstep(0.22, 0.0, r), halo = pow(max(1.0 - r, 0.0), 3.0);
	float rays = pow(max(1.0 - abs(q.x) * 6.0, 0.0), 2.0) * max(1.0 - abs(q.y), 0.0) + pow(max(1.0 - abs(q.y) * 6.0, 0.0), 2.0) * max(1.0 - abs(q.x), 0.0);
	ALBEDO = tint * (core * 8.0 + halo * 1.0 + rays * 0.6) * v_on * (0.4 + 0.6 * strength);
}
