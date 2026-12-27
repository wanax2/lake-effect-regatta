// Lake / sea surface. The mesh follows the camera; the wave components are the simulation's own (LfxSim.waves),
// so the boats ride exactly the water that is drawn. Everything else here is how that water looks:
// screen-space + sky reflection, refraction with depth absorption, light through the crests, whitecaps (Monahan
// coverage for the local wind), lingering foam, the surf line, wind streaks, puffs and lulls, rain rings.
shader_type spatial;
render_mode cull_back, depth_draw_always, specular_schlick_ggx;

uniform sampler2D screen_tex : hint_screen_texture, repeat_disable, filter_linear_mipmap;   // (mipmap: the reflections ask for softer levels - without it every textureLod below read the sharp picture)
uniform sampler2D depth_tex : hint_depth_texture, repeat_disable, filter_nearest;
uniform sampler2D ripple_a : hint_normal, repeat_enable, filter_linear_mipmap_anisotropic;
uniform sampler2D ripple_b : hint_normal, repeat_enable, filter_linear_mipmap_anisotropic;
uniform sampler2D foam_noise : repeat_enable, filter_linear_mipmap;
uniform sampler2D gust_tex : repeat_disable, filter_linear;      // local wind / mean wind round gust_center
uniform vec2 gust_center = vec2(0.0);
uniform float gust_size = 3000.0;
uniform float gust_view = 0.0;                                   // 1: exaggerate the wind on the water (the G key)
uniform sampler2D bed_tex : repeat_disable, filter_linear;       // ground height round bed_center (negative = depth of water)
uniform vec2 bed_center = vec2(0.0);
uniform float bed_size = 0.0;                                    // 0: no depth map yet

uniform int w_n = 0;
uniform vec2 w_dir[14];
uniform float w_k[14];
uniform float w_a[14];
uniform float w_ph[14];
uniform float w_w[14];

uniform vec2 cam_xz = vec2(0.0);          // world position of the mesh centre
uniform vec2 wind_dir = vec2(0.0, 1.0);   // direction the wind blows towards
uniform float wind_kn = 10.0;
uniform float sim_time = 0.0;
uniform vec3 sun_dir = vec3(0.3, 0.8, 0.3);       // towards the sun (or the moon at night), world space
uniform vec3 sun_color = vec3(1.0);               // colour x energy of that light
uniform float rain = 0.0;                          // 0..1
uniform int ssr_steps = 16;                        // 0 = sky reflection only
uniform vec3 deep_color : source_color = vec3(0.020, 0.105, 0.115);
uniform vec3 shallow_color : source_color = vec3(0.055, 0.19, 0.165);
uniform vec3 sss_color : source_color = vec3(0.06, 0.34, 0.27);
uniform vec3 absorb = vec3(0.60, 0.32, 0.36);     // per metre: lake water takes the red out first
uniform float ambient = 1.0;                       // 0.05 at night .. 1 by day (dims the body colour and foam)

varying vec2 v_rel;
varying float v_h;
varying float v_glint;
varying float v_rough;

void vertex() {
	vec2 p = VERTEX.xz;
	float dist = length(p);
	float h = 0.0;
	for (int i = 0; i < w_n; i++) {
		float fade = 1.0 - smoothstep(0.5, 1.4, w_k[i] * dist * 0.05);   // the grid coarsens with distance
		h += fade * w_a[i] * sin(w_k[i] * dot(w_dir[i], p) + w_ph[i]);
	}
	VERTEX.y = h;
	v_rel = p;
	v_h = h;
}

float scene_depth(vec2 uv, mat4 inv_proj) {
	float d = clamp(texture(depth_tex, uv).r, 0.0000002, 0.9999998);   // never the far plane itself: that divides by zero
#if CURRENT_RENDERER == RENDERER_COMPATIBILITY
	vec4 v = inv_proj * vec4(uv * 2.0 - 1.0, d * 2.0 - 1.0, 1.0);
#else
	vec4 v = inv_proj * vec4(uv * 2.0 - 1.0, d, 1.0);
#endif
	return clamp(-v.z / v.w, 0.0, 200000.0);
}

float hash21(vec2 p) { p = fract(p * vec2(123.34, 345.45)); p += dot(p, p + 34.345); return fract(p.x * p.y); }

// expanding rings where raindrops land: returns a slope to add to the surface
vec2 rain_rings(vec2 p, float t) {
	vec2 acc = vec2(0.0);
	for (int layer = 0; layer < 2; layer++) {
		vec2 q = p * (layer == 0 ? 2.3 : 1.4) + float(layer) * 17.3;
		vec2 cell = floor(q); vec2 f = fract(q) - 0.5;
		float rnd = hash21(cell + float(layer) * 7.1);
		float age = fract(t * (0.9 + 0.5 * rnd) + rnd * 7.0);
		vec2 c = (vec2(hash21(cell + 1.7), hash21(cell + 9.2)) - 0.5) * 0.5;
		float d = length(f - c);
		float ring = sin((d - age * 0.45) * 60.0) * smoothstep(0.06, 0.0, abs(d - age * 0.45)) * (1.0 - age);
		acc += normalize(f - c + 1e-5) * ring;
	}
	return acc;
}

void fragment() {
	vec2 wxz = v_rel + cam_xz;
	float dist = length(v_rel);
	float foot = max(length(dFdx(v_rel)), length(dFdy(v_rel)));
	// analytic slope of the simulated waves, and the same sea a little earlier (for the foam the crests leave behind)
	vec2 slope = vec2(0.0);
	float hs2 = 0.0, h_now = 0.0, h_lag = 0.0, h_lag2 = 0.0;
	for (int i = 0; i < w_n; i++) {
		float fade = 1.0 - smoothstep(0.7, 2.4, w_k[i] * foot);
		float ph = w_k[i] * dot(w_dir[i], v_rel) + w_ph[i];
		slope += fade * w_a[i] * w_k[i] * cos(ph) * w_dir[i];
		h_now += w_a[i] * sin(ph);
		h_lag += w_a[i] * sin(ph + w_w[i] * 1.1);
		h_lag2 += w_a[i] * sin(ph + w_w[i] * 2.4);
		hs2 += w_a[i] * w_a[i];
	}
	float hs = 4.0 * sqrt(hs2 * 0.5);
	// the local wind: puffs and lulls travel with the simulation's gust field
	float g = texture(gust_tex, (wxz - gust_center) / gust_size + 0.5).r;
	g = mix(1.0, g, smoothstep(0.5, 0.42, max(abs(wxz.x - gust_center.x), abs(wxz.y - gust_center.y)) / gust_size));
	float local_kn = wind_kn * g;
	float ruffle = smoothstep(1.2, 9.0, local_kn) * (0.55 + 0.45 * smoothstep(9.0, 26.0, local_kn));   // 0 glassy .. 1 fully ruffled
	// capillary ripples: three layers drifting downwind
	vec2 drift = wind_dir * sim_time;
	vec2 r1 = texture(ripple_a, wxz * 0.21 - drift * 0.09).xy * 2.0 - 1.0;
	// The two coarse layers repeat every 21 m and 91 m, which from a masthead or a hill showed as a grid across the lake.
	// Each is now two copies of itself at unlike scales and a turned angle, cross-faded by a slow noise, so no one
	// repeat runs on for long.
	float mixw = smoothstep(0.35, 0.65, texture(foam_noise, wxz * 0.0037 + 0.21).r);
	const mat2 turn = mat2(vec2(0.82, 0.57), vec2(-0.57, 0.82));
	vec2 r2 = mix(texture(ripple_b, wxz * 0.047 - drift * 0.05 + 0.37).xy, texture(ripple_b, turn * wxz * 0.0393 - drift * 0.05 + 0.71).xy, mixw) * 2.0 - 1.0;
	vec2 r3 = texture(ripple_a, wxz * 0.9 - drift * 0.22).xy * 2.0 - 1.0;
	vec2 r4 = mix(texture(ripple_b, wxz * 0.011 - drift * 0.012 + 0.11).xy, texture(ripple_b, turn * wxz * 0.0083 - drift * 0.012 + 0.53).xy, 1.0 - mixw) * 2.0 - 1.0;
	float close_in = 1.0 - smoothstep(6.0, 60.0, dist);
	// ripples smaller than a pixel must not tilt the surface (far water would stop mirroring the sky): they fade out
	// with the pixel's footprint on the water and come back as roughness instead
	float k1 = 1.0 - smoothstep(1.5, 7.0, foot), k2 = 1.0 - smoothstep(6.0, 30.0, foot), k3 = 1.0 - smoothstep(0.3, 1.5, foot), k4 = 1.0 - smoothstep(25.0, 120.0, foot);
	slope += (r1 * 0.20 * k1 + r2 * 0.17 * k2 + r3 * 0.12 * close_in * k3) * (0.04 + 1.25 * ruffle) + r4 * 0.03 * (0.3 + ruffle) * k4;
	float unresolved = (1.0 - (k1 + k2) * 0.5) * (0.04 + 0.5 * ruffle);
	if (rain > 0.01) slope += rain_rings(wxz, sim_time) * 0.35 * rain * (1.0 - smoothstep(25.0, 70.0, dist));
	vec3 nw = normalize(vec3(-slope.x, 1.0, -slope.y));
	NORMAL = normalize((VIEW_MATRIX * vec4(nw, 0.0)).xyz);
	vec3 view_w = normalize((INV_VIEW_MATRIX * vec4(normalize(VIEW), 0.0)).xyz);   // surface -> camera

	// ---- what is under the surface
	float surf = -VERTEX.z;
	float thick0 = scene_depth(SCREEN_UV, INV_PROJECTION_MATRIX) - surf;
	// refraction: the bed wobbles with the ripples, but things just under the surface (keels, rudders, mooring posts) stay where
	// they are - the shift grows with the depth of water in front of what is seen, and a shifted sample that lands on something
	// much nearer than the straight ray (the edge of an appendage) is dropped, so no copy of it appears in the open water beside it
	vec2 ruv = SCREEN_UV + (VIEW_MATRIX * vec4(nw.x, 0.0, nw.z, 0.0)).xy * 0.03 * smoothstep(0.6, 4.0, thick0) / (1.0 + surf * 0.05);
	float thick = scene_depth(ruv, INV_PROJECTION_MATRIX) - surf;
	if (thick < 0.0 || thick < thick0 * 0.6 - 0.3) { ruv = SCREEN_UV; thick = thick0; }
	thick = clamp(thick, 0.0, 5000.0);
	thick0 = clamp(thick0, 0.0, 5000.0);
	// charted depth of the water here (steadier than the view ray far from the camera)
	float wd = 40.0;
	if (bed_size > 0.0) {
		vec2 buv = (wxz - bed_center) / bed_size + 0.5;
		float inside = step(max(abs(buv.x - 0.5), abs(buv.y - 0.5)), 0.49);
		wd = mix(40.0, max(0.0, -texture(bed_tex, buv).r), inside);
	}
	vec3 scene = textureLod(screen_tex, ruv, 0.0).rgb;
	float cosv = clamp(dot(normalize(VIEW), NORMAL), 0.0, 1.0);
	float fres = 0.02 + 0.98 * pow(1.0 - cosv, 5.0);
	vec3 trans = exp(-absorb * thick * 3.2);
	float opt = 1.0 - (trans.r + trans.g + trans.b) / 3.0;
	trans *= 0.5 * exp(-thick * 0.45);   // surface scatter and the murk of lake water: a white keel a metre down is a dim shape, not a lamp
	float body_depth = min(max(thick * max(cosv, 0.25), 0.0), wd);      // vertical water under this pixel
	vec3 body = mix(shallow_color, deep_color, smoothstep(0.0, 4.5, body_depth));
	body *= 1.0 - 0.34 * clamp(g - 1.0, -0.5, 0.9) * smoothstep(3.0, 9.0, wind_kn);   // puffs read darker, lulls paler
	body *= 0.25 + 0.75 * ambient;

	// ---- foam: whitecaps where the sea is breaking, what they leave behind, wind streaks, the surf line, hulls and walls
	float fn = texture(foam_noise, wxz * 0.13 + drift * 0.02).r;
	float fn2 = texture(foam_noise, wxz * 0.031 - drift * 0.01).r;
	float fn3 = texture(foam_noise, wxz * 0.47 + drift * 0.03).r;
	float fn4 = texture(foam_noise, wxz * 1.7 + drift * 0.04).r;
	float u10 = local_kn * 0.5144;
	float cover = clamp(3.84e-6 * pow(max(u10, 0.1), 3.41), 0.0, 0.25);      // Monahan & O'Muircheartaigh whitecap fraction
	float breaking = smoothstep(0.0005, 0.012, cover) * smoothstep(3.0, 6.5, u10);
	float lacy = fn2 * 0.35 + fn * 0.30 + fn3 * 0.2 + fn4 * 0.15;
	float inv_hs = 1.0 / max(hs, 0.05);
	float th = mix(0.86, 0.60, smoothstep(0.0, 0.08, cover));
	float lace = smoothstep(0.38, 0.62, fn3 * 0.55 + fn4 * 0.45);                    // foam is lace, not paint
	float crest = smoothstep(th, th + 0.10, h_now * inv_hs * 0.62 + lacy * 0.62) * (0.35 + 0.65 * lace);
	float old1 = smoothstep(th, th + 0.10, h_lag * inv_hs * 0.62 + lacy * 0.62) * lace * smoothstep(0.35, 0.6, fn);
	float old2 = smoothstep(th, th + 0.10, h_lag2 * inv_hs * 0.62 + lacy * 0.62) * lace * smoothstep(0.50, 0.7, fn);
	float white = breaking * clamp(crest + 0.60 * old1 + 0.35 * old2, 0.0, 1.0);
	// Langmuir streaks: foam and slick lines lying along the wind once it blows
	vec2 wperp = vec2(-wind_dir.y, wind_dir.x);
	vec2 suv = vec2(dot(wxz, wperp) * 0.055, dot(wxz, wind_dir) * 0.0022 - sim_time * 0.004);
	float streak = smoothstep(0.62, 0.72, texture(foam_noise, suv).r + (fn3 - 0.5) * 0.10) * smoothstep(0.40, 0.62, fn3 * 0.55 + fn4 * 0.45) * smoothstep(0.35, 0.6, fn) * smoothstep(14.0, 24.0, local_kn) * (1.0 - smoothstep(150.0, 600.0, dist));
	// the surf line: bands of foam running up the last half metre of water, from the charted depth and from the view ray
	float lap = 0.5 + 0.5 * sin(sim_time * 1.1 + wxz.x * 0.21 + wxz.y * 0.17 + fn * 3.0);
	float shore_d = thick0;
	float surfline = smoothstep(0.22 + 0.30 * lap + 0.5 * clamp(hs, 0.0, 1.5), 0.0, shore_d) * smoothstep(0.38, 0.70, fn * 0.7 + fn3 * 0.3 + 0.25 * lap) * (0.45 + 0.55 * smoothstep(0.05, 0.5, hs));
	float contact = smoothstep(0.10, 0.0, thick0) * (1.0 - smoothstep(40.0, 120.0, dist));
	float foam = clamp(surfline * 0.85 + contact * 0.6 + white * 0.85 + streak * 0.16, 0.0, 1.0) * (1.0 - smoothstep(700.0, 2500.0, dist));
	// far away the whitecaps are smaller than a pixel: they lift the sea's brightness instead
	float far_white = breaking * cover * 2.2 * smoothstep(400.0, 2500.0, dist);

	// ---- light through the crests: looking towards the sun, the thin water at the top of a wave glows green
	float toward = pow(clamp(dot(-view_w, normalize(vec3(sun_dir.x, 0.0, sun_dir.z) + vec3(1e-4))), 0.0, 1.0), 3.0);
	float lift = smoothstep(0.0, 0.5, h_now * inv_hs) * clamp(hs * 1.4, 0.0, 1.0);
	vec3 sss = sss_color * sun_color * (0.10 + 0.9 * toward) * lift * smoothstep(-0.05, 0.25, sun_dir.y) * (1.0 - smoothstep(60.0, 500.0, dist)) * 0.32;

	// ---- reflection. The engine's own sky reflection is weak at grazing angles, so the mirror image is taken from the
	// picture itself: first a short march for things standing on or near the water (hulls, piers, the shore), then
	// whatever lies where the reflected ray leaves for the distance - sky, cloud, a far shore or a skyline.
	float hit = 0.0;
	vec3 refl_col = vec3(0.0);
	{
		vec3 vdir = -normalize(VIEW);
		// the long reflection, not every ripple - and where the ripples are too small for a pixel to hold (far water in a
		// breeze), none of them at all
		vec3 n_ssr = normalize(mix(NORMAL, (VIEW_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).xyz, 0.55 + 0.45 * smoothstep(0.05, 0.3, unresolved)));
		vec3 rdir = reflect(vdir, n_ssr);
		// Far things (sky, cloud, a far shore, a skyline) are looked up where the reflected ray leaves for the distance.
		// One pixel stands for many wavelets, so it is asked four times, from this pixel's own tilt to dead flat, and the
		// answers are averaged: a bank's image then fades down the water instead of breaking into hard dashes.
		vec3 up_v = (VIEW_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).xyz;
		float flat0 = 0.55 + 0.45 * smoothstep(0.05, 0.3, unresolved);
		float lod_far = 1.0 + 3.0 * clamp(unresolved * 2.0 + ruffle * 0.5, 0.0, 1.0);
		vec3 acc = vec3(0.0); float accw = 0.0;
		for (int k = 0; k < 4; k++) {
			vec3 nk = normalize(mix(NORMAL, up_v, mix(flat0, 1.0, float(k) / 3.0)));
			vec4 far_clip = PROJECTION_MATRIX * vec4(reflect(vdir, nk), 0.0);
			if (far_clip.w <= 1e-4) continue;
			vec2 uv = far_clip.xy / far_clip.w * 0.5 + 0.5;
			// off the sides the edge of the picture stands in; off the top there is nothing to show and the engine's reflection takes over
			float top_fade = 1.0 - smoothstep(0.90, 1.0, uv.y);
			uv = clamp(uv, vec2(0.003), vec2(0.997));
			// (only things that really are far away: a sail or a hull a few metres off is not where this lookup says it is, and
			// taking it from here hung a ghost of the sail on the water in front of the boat. Near things are the march's job.)
			float fd = scene_depth(uv, INV_PROJECTION_MATRIX);
			float w = top_fade * smoothstep(90.0, 160.0, fd) * step(surf * 1.25, fd);
			if (w > 0.0) { acc += min(textureLod(screen_tex, uv, lod_far).rgb, vec3(6.0)) * w; accw += w; }
		}
		if (accw > 0.0) { hit = accw * 0.25; refl_col = acc / accw; }
		if (ssr_steps > 0 && rdir.z < 0.2) {
			vec3 p = VERTEX;
			float step_len = max(0.35, surf * 0.035);
			float jitter = fract(52.9829189 * fract(dot(FRAGCOORD.xy, vec2(0.06711056, 0.00583715))));   // even, still dither: no sparkle from frame to frame
			p += rdir * step_len * jitter;
			bool in_front = true;
			for (int i = 0; i < ssr_steps; i++) {
				vec3 prev = p;
				p += rdir * step_len;
				step_len *= 1.30;
				vec4 clip = PROJECTION_MATRIX * vec4(p, 1.0);
				vec2 uv = clip.xy / clip.w * 0.5 + 0.5;
				if (clip.w <= 0.0 || uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0) break;
				float sd = scene_depth(uv, INV_PROJECTION_MATRIX);
				float pd = -p.z;
				bool behind = sd < 150000.0 && pd > sd;
				if (behind && in_front) {
					// The ray has gone from in front of the picture to behind it. Home in on where, then ask whether it
					// really went THROUGH a surface there (the gap closes to nothing) or only slipped in behind the
					// outline of something nearer - a sail, a boom, a hull - which is no reflection at all. The old test
					// allowed two metres of slack, and with the dither that drew a speckled curtain under the boom.
					vec3 lo = prev, hi = p;
					for (int k = 0; k < 6; k++) {
						vec3 mid = (lo + hi) * 0.5;
						vec4 mc = PROJECTION_MATRIX * vec4(mid, 1.0);
						vec2 muv = mc.xy / mc.w * 0.5 + 0.5;
						if (-mid.z > scene_depth(muv, INV_PROJECTION_MATRIX)) { hi = mid; uv = muv; pd = -mid.z; } else lo = mid;
					}
					float gap = pd - scene_depth(uv, INV_PROJECTION_MATRIX);
					if (gap < 0.02 + step_len * 0.10 + pd * 0.003) {
						vec2 e = smoothstep(vec2(0.0), vec2(0.08), uv) * (1.0 - smoothstep(vec2(0.92), vec2(1.0), uv));
						float h2 = e.x * e.y * (1.0 - smoothstep(float(ssr_steps) * 0.75, float(ssr_steps), float(i)));
						// (ruffled water does not hold a picture of what stands high above it: a sail's image breaks up in a
						// breeze, while the hull's own waterline, a pier or a bank still show)
						float hgt = dot(hi - VERTEX, (VIEW_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).xyz);
						h2 *= 1.0 - 0.8 * ruffle * smoothstep(0.4, 1.6, hgt);
						refl_col = mix(refl_col, textureLod(screen_tex, uv, clamp(log2(max(pd * 0.012, 1.0)), 0.0, 2.5) + 2.0 * clamp(unresolved * 2.0, 0.0, 1.0)).rgb, h2);
						hit = max(hit, h2);
						break;
					}
				}
				in_front = !behind;
			}
		}
	}
	hit *= 1.0 - foam;

	float lit_foam = 0.25 + 0.75 * ambient;
	ALBEDO = mix(body * opt + vec3(far_white) * lit_foam, vec3(0.90) , foam);
	EMISSION = (scene * trans * (1.0 - fres) + sss) * (1.0 - foam) + refl_col * fres * hit;
	float gv = 1.0 - gust_view * clamp((g - 1.0) * 2.2, -0.5, 0.78);   // gust view: puffs dark, lulls pale
	ALBEDO *= gv; EMISSION *= gv;
	ROUGHNESS = mix(0.035 + 0.11 * ruffle + 0.06 * rain + unresolved * 0.30, 0.75, foam);
	v_glint = (1.0 - foam) * (1.0 - smoothstep(0.0, 0.6, unresolved) * 0.5);
	v_rough = clamp(0.085 + 0.07 * ruffle + 0.05 * rain + unresolved * 0.45, 0.04, 0.5);
	// where the mirror image has nothing to show (the reflected ray leaves the top of the picture: water close under the eye)
	// the engine's own sky reflection stands in; the sun's glitter is added in light()
	SPECULAR = 0.5 * (1.0 - hit * mix(0.45, 1.0, smoothstep(0.05, 0.5, fres)));
	METALLIC = 0.0;
}

// Sunlight on the water: the body colour is lit as a matt surface, and the sun itself shows only as glitter - a narrow
// highlight on the facets that happen to mirror it, so it gathers into a path towards the sun instead of a haze
// over the whole lake.
void light() {
	float ndl = clamp(dot(NORMAL, LIGHT), 0.0, 1.0);
	DIFFUSE_LIGHT += ndl * ATTENUATION * LIGHT_COLOR / PI;
	vec3 hv = normalize(LIGHT + VIEW);
	float ndh = clamp(dot(NORMAL, hv), 0.0, 1.0);
	float a2 = v_rough * v_rough; a2 *= a2;
	float dd = ndh * ndh * (a2 - 1.0) + 1.0;
	float D = a2 / (PI * dd * dd);
	float F = 0.02 + 0.98 * pow(1.0 - clamp(dot(VIEW, hv), 0.0, 1.0), 5.0);
	float ndv = max(dot(NORMAL, VIEW), 0.08);
	SPECULAR_LIGHT += min(D * F / (4.0 * ndv), 12.0) * ndl * ATTENUATION * LIGHT_COLOR * v_glint;
}
