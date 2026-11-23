// Wakes: turbulent foam astern and at the bow (COLOR.r = 1) and the thin crests of the Kelvin wave arms (COLOR.r = 0).
// COLOR.a = strength, UV.x = across the strip, UV.y = age in seconds. The mesh rides the simulation's wave surface.
shader_type spatial;
render_mode blend_premul_alpha, depth_draw_never, cull_disabled, specular_disabled;
uniform sampler2D foam_noise : repeat_enable, filter_linear_mipmap;
uniform int w_n = 0;                       // the water's waves (same as water.gdshader): 0 = the mesh already rides them
uniform vec2 w_dir[14];
uniform float w_k[14];
uniform float w_a[14];
uniform float w_ph[14];
uniform vec2 cam_xz = vec2(0.0);
varying vec3 wp;

void vertex() {
	wp = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	// ride the rendered water exactly: the same sum (and the same fade with distance) as the water surface
	vec2 p = wp.xz - cam_xz; float dist = length(p); float h = 0.0;
	for (int i = 0; i < w_n; i++) {
		float fade = 1.0 - smoothstep(0.5, 1.4, w_k[i] * dist * 0.05);
		h += fade * w_a[i] * sin(w_k[i] * dot(w_dir[i], p) + w_ph[i]);
	}
	VERTEX.y += h; wp.y += h;
	// the water surface is drawn from a grid (linear between its vertices): pull the foam 1.2 % towards the eye
	// (same place on screen, a little nearer in depth) so it never sinks under the rendered surface
	vec4 vp = MODELVIEW_MATRIX * vec4(VERTEX, 1.0);
	vp.xyz *= 0.988;
	POSITION = PROJECTION_MATRIX * vp;
}

void fragment() {
	float a = COLOR.a; float kind = COLOR.r;
	float edge = sin(3.14159 * clamp(UV.x, 0.0, 1.0));
	float n1 = texture(foam_noise, wp.xz * 0.35 + vec2(0.0, UV.y * 0.02)).r;
	float n2 = texture(foam_noise, wp.xz * 1.3 + vec2(0.37, 0.11)).r;
	float n = n1 * 0.65 + n2 * 0.35;
	// foam breaks up into streaks and patches as it ages / weakens
	float cover = clamp(a * (0.5 + 0.5 * edge), 0.0, 1.0);
	float thresh = mix(0.76, 0.20, cover);                 // even the densest foam keeps streaks of open water
	float foam = smoothstep(thresh, thresh + 0.25, n) * smoothstep(0.0, 0.25, edge);
	float crest = a * edge * edge * smoothstep(0.25, 0.75, n1 + 0.25 * n2) * 0.7;
	// foam covers the water (alpha); wave crests only add light (premultiplied, zero alpha)
	float fa = clamp(foam * (0.45 + 0.55 * edge), 0.0, 1.0) * 0.9 * kind;
	float add = crest * 0.5 * (1.0 - kind);
	ALBEDO = vec3(0.93, 0.96, 0.97) * (fa + add);
	ROUGHNESS = 0.9;
	NORMAL = normalize((VIEW_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).xyz);
	ALPHA = fa;
}
