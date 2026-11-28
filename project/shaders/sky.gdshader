// Sky: time of day, sun, moon and stars, two layers of lit cloud driven by the simulation's cloud cover, and the
// squall line of an approaching front (wall cloud with a pale shelf, rain shaft under it, lightning inside it).
shader_type sky;
uniform sampler2D cloud_noise : repeat_enable, filter_linear_mipmap;
uniform float cloud_cover = 0.35;
uniform vec2 cloud_offset = vec2(0.0);
uniform vec3 sun_dir = vec3(0.3, 0.8, 0.3);      // towards the sun
uniform vec3 moon_dir = vec3(-0.3, 0.5, -0.3);
uniform float sun_energy = 1.0;                   // what gets through to the disc (cloud, squall)
uniform float gloom = 0.0;                        // 0..1 darkening under a squall
uniform float haze = 0.0;                         // 0..1 fog / poor visibility whitening the lower sky
uniform vec3 haze_color = vec3(0.76, 0.79, 0.81);
uniform vec4 front = vec4(0.0, 1.0, -1e9, 7000.0);   // travel direction (x,z), metres the line is past the camera (<0 still coming), rain width
uniform float squall = 0.0;                       // 0 = no front
uniform float storm = 0.0;
uniform float flash = 0.0;                        // lightning brightness now
uniform vec2 flash_dir = vec2(0.0, 1.0);          // horizontal direction of the strike
uniform float star_turn = 0.0;

float hash31(vec3 p) { p = fract(p * vec3(0.1031, 0.1030, 0.0973)); p += dot(p, p.yzx + 33.33); return fract((p.x + p.y) * p.z); }

void sky() {
	vec3 d = normalize(EYEDIR);
	vec3 L = normalize(sun_dir);
	float se = L.y;                                   // sine of the sun's elevation
	float day = smoothstep(-0.12, 0.25, se);
	float low = 1.0 - smoothstep(0.0, 0.32, se);      // 1 at sunrise / sunset
	float dusk = smoothstep(-0.20, 0.02, se);         // twilight glow still in the sky after sunset
	vec3 zen = mix(vec3(0.0030, 0.0048, 0.0130), vec3(0.060, 0.19, 0.50), day);
	vec3 hor = mix(vec3(0.010, 0.015, 0.028), vec3(0.46, 0.62, 0.80), day);
	float sd = max(dot(d, L), 0.0);
	float az_sun = max(dot(normalize(d.xz + vec2(1e-5)), normalize(L.xz + vec2(1e-5))), 0.0);
	// sunset: orange along the horizon, strongest towards the sun, pink higher up and on the far side
	vec3 glow_c = mix(vec3(0.95, 0.42, 0.14), vec3(0.85, 0.30, 0.22), 1.0 - az_sun);
	hor = mix(hor, glow_c * (0.10 + 0.90 * dusk) * (0.35 + 0.65 * pow(az_sun, 2.0)), low * 0.80 * dusk);
	zen = mix(zen, vec3(0.09, 0.11, 0.30) * (0.15 + 0.85 * day), low * 0.5);
	float y = max(d.y, 0.0);
	vec3 col = mix(hor, zen, pow(y, 0.42));
	// overcast greys the whole dome; a squall overhead darkens it
	float oc = smoothstep(0.55, 1.0, cloud_cover);
	vec3 grey = vec3(0.34, 0.37, 0.41) * (0.03 + 0.97 * day);
	col = mix(col, grey * (0.75 + 0.5 * y), oc * 0.8);
	// warm glow round a low sun, tighter halo round a high one
	col += mix(vec3(1.0, 0.92, 0.80), vec3(1.0, 0.50, 0.18), low) * (pow(sd, 8.0) * 0.22 * (0.4 + low) + pow(sd, 180.0) * 0.9) * smoothstep(-0.1, 0.05, se) * sun_energy;
	// stars and the moon
	float night = 1.0 - smoothstep(-0.16, 0.0, se);
	vec3 M = normalize(moon_dir);
	if (night > 0.01 && d.y > -0.02) {
		float cs = cos(star_turn), sn = sin(star_turn);
		vec3 sdir = vec3(d.x * cs - d.z * sn, d.y, d.x * sn + d.z * cs);
		vec3 cell = floor(sdir * 190.0);
		float h = hash31(cell);
		vec3 centre = (cell + 0.5 + (vec3(hash31(cell + 3.1), hash31(cell + 7.7), hash31(cell + 1.3)) - 0.5) * 0.6) / 190.0;
		float star = smoothstep(0.0017, 0.0004, length(sdir - normalize(centre) * length(sdir))) * step(0.986, h);
		float tw = 0.75 + 0.25 * sin(TIME * (2.0 + 6.0 * hash31(cell + 5.5)) + h * 40.0);
		col += vec3(0.9, 0.95, 1.0) * star * tw * (0.15 + 0.9 * pow(hash31(cell + 9.9), 3.0)) * night * (1.0 - oc) * smoothstep(-0.02, 0.15, d.y);
		float md = dot(d, M);
		col += vec3(0.55, 0.62, 0.75) * (pow(max(md, 0.0), 60.0) * 0.05 + pow(max(md, 0.0), 900.0) * 0.25) * night * (1.0 - 0.8 * oc);
		if (!AT_CUBEMAP_PASS) col += vec3(1.0, 0.98, 0.92) * 1.6 * smoothstep(0.99990, 0.99994, md) * night * (1.0 - oc);
	}
	float cloud_alpha = 0.0;
	if (d.y > 0.0) {
		// two cloud decks on flat layers; each is lit by stepping the density towards the sun
		vec2 uv = d.xz / (d.y + 0.10) * 0.11 + cloud_offset;
		vec2 toward_sun = normalize(L.xz + vec2(1e-5)) * 0.018;
		float n = texture(cloud_noise, uv).r * 0.60 + texture(cloud_noise, uv * 2.7 + 0.31).r * 0.26 + texture(cloud_noise, uv * 7.1).r * 0.10 + texture(cloud_noise, uv * 17.0 + 0.7).r * 0.04;
		float n_sun = texture(cloud_noise, uv + toward_sun).r * 0.60 + texture(cloud_noise, (uv + toward_sun) * 2.7 + 0.31).r * 0.26 + 0.07;
		// (the noise bunches round its middle value: a straight scale left a fair-weather sky almost bare, so light cover gets a head start)
		float cov = min(0.14 * smoothstep(0.02, 0.12, cloud_cover) + 0.64 * pow(max(cloud_cover, 0.0), 0.75), 0.80) + 0.14 * gloom;
		float c = smoothstep(1.0 - cov - 0.16, 1.0 - cov + 0.16, n) * smoothstep(0.0, 0.10, d.y);
		float thickn = smoothstep(1.0 - cov - 0.05, 1.0 - cov + 0.40, n);
		float shadowed = smoothstep(-0.10, 0.22, n_sun - n) * 0.0 + smoothstep(1.0 - cov - 0.10, 1.0 - cov + 0.30, n_sun);   // more cloud towards the sun = this bit is in shade
		vec3 sunc = mix(vec3(1.0, 0.97, 0.92), vec3(1.0, 0.55, 0.30), low);
		vec3 lit = sunc * (0.03 + 1.05 * day) * (1.0 - 0.45 * oc) + pow(sd, 6.0) * vec3(1.0, 0.7, 0.45) * 0.6 * dusk;
		vec3 shade = (mix(hor, zen, 0.6) * 0.55 + vec3(0.07, 0.08, 0.10) * day) * (1.0 - 0.35 * oc);
		vec3 base_c = mix(lit, shade, clamp(thickn * 0.55 + shadowed * 0.5, 0.0, 0.95));
		base_c += sunc * pow(sd, 24.0) * (1.0 - thickn) * 0.8 * day;                     // silver lining
		base_c = mix(base_c, vec3(0.022, 0.026, 0.038) + vec3(0.07, 0.08, 0.10) * pow(max(dot(d, M), 0.0), 3.0), night);
		// high thin cirrus above the main deck
		vec2 uv2 = d.xz / (d.y + 0.25) * 0.045 + cloud_offset * 0.4 + 0.5;
		float ci = smoothstep(0.52, 0.80, texture(cloud_noise, uv2 * vec2(1.0, 2.6)).r * 0.7 + texture(cloud_noise, uv2 * 5.3).r * 0.3) * smoothstep(0.02, 0.3, d.y) * 0.35 * (1.0 - oc) * smoothstep(0.1, 0.45, cloud_cover);
		col = mix(col, mix(lit, col, 0.35), ci * (1.0 - night * 0.8));
		col = mix(col, base_c, c * 0.94);
		cloud_alpha = c;
	} else {
		col = mix(hor, hor * 0.45, smoothstep(0.0, -0.25, d.y));   // below the horizon (seen only in reflections)
	}
	// ---- the squall line
	if (squall > 0.001) {
		vec2 fn = normalize(front.xy);
		float D = -front.z;                                   // metres to the gust front (negative: it has passed)
		vec2 hdir = normalize(d.xz + vec2(1e-5));
		float facing = dot(hdir, -fn);                        // looking towards where it comes from
		float along = dot(d.xz, vec2(-fn.y, fn.x)) / max(length(d.xz), 1e-4);
		float ragged = texture(cloud_noise, hdir * 0.55 + cloud_offset * 0.2).r;
		float ragged2 = texture(cloud_noise, hdir * 1.9 + vec2(d.y * 2.3, d.y * 1.7) + cloud_offset * 0.4).r;
		float ragged3 = texture(cloud_noise, hdir * 5.0 + vec2(d.y * 7.0, -d.y * 5.0) + cloud_offset * 0.7).r;
		float dark = 0.0, shelf = 0.0, shaft = 0.0;
		float base_h = 520.0 + 260.0 * ragged, top_h = mix(5500.0, 11500.0, storm) * (0.75 + 0.5 * ragged);
		if (D > 0.0) {
			// the wall ahead: where this ray meets the vertical plane of the front, how high is it?
			float s = D / max(facing, 0.02);
			float hgt = s * d.y / max(length(d.xz), 1e-4);
			float seen = smoothstep(0.02, 0.14, facing) * (1.0 - smoothstep(18000.0, 60000.0, s));
			float edge = hgt + (ragged2 - 0.5) * 260.0 + (ragged3 - 0.5) * 90.0;
			// the cloud itself: from its base up to the anvil
			dark = smoothstep(base_h * 0.82, base_h * 1.02, edge) * (1.0 - smoothstep(top_h * 0.75, top_h, hgt + 1400.0 * (ragged2 - 0.3))) * seen;
			// the shelf: a paler roll along the leading edge, just above the base
			shelf = smoothstep(base_h * 0.86, base_h * 1.0, edge) * (1.0 - smoothstep(base_h * 1.15, base_h * 1.7, edge)) * seen;
			// rain falling out of it: a curtain from the base to the water
			shaft = (1.0 - smoothstep(base_h * 0.80, base_h * 1.0, edge)) * seen * step(0.0, d.y + 0.02) * (0.75 + 0.25 * ragged3);
		} else {
			// it is overhead: a low dark ceiling, thinning behind once the rain band has gone through
			float behind = -D;
			float under = 1.0 - smoothstep(front.w * 0.7, front.w + 2500.0, behind);
			dark = under * smoothstep(-0.02, 0.06, d.y) * (0.8 + 0.2 * ragged2);
			shaft = under * (1.0 - smoothstep(0.0, 0.25, d.y)) * 0.6;
		}
		float k = clamp(squall * 1.4, 0.0, 1.0);
		vec3 wall_c = mix(vec3(0.085, 0.10, 0.125), vec3(0.035, 0.042, 0.06), storm) * (0.04 + 0.96 * day) * (0.8 + 0.5 * ragged2);
		vec3 shelf_c = vec3(0.21, 0.235, 0.26) * (0.04 + 0.96 * day) * (0.8 + 0.5 * ragged3);
		// the rain curtain: darkest under the base, with slanting streaks, thinning towards the water
		float streaks = texture(cloud_noise, vec2(along * 6.0 + d.y * 1.3, d.y * 0.6) + cloud_offset * 0.5).r;
		vec3 rain_c = vec3(0.105, 0.125, 0.15) * (0.04 + 0.96 * day) * (0.80 + 0.45 * streaks) * (1.0 + 0.5 * smoothstep(0.12, 0.0, d.y));
		col = mix(col, rain_c, clamp(shaft * k * 1.15, 0.0, 0.97));
		col = mix(col, wall_c, clamp(dark * k * 1.1, 0.0, 0.97));
		col = mix(col, shelf_c, clamp(shelf * k * 0.75, 0.0, 1.0));
		// lightning lights the cloud from inside
		float fa = pow(max(dot(hdir, normalize(flash_dir + vec2(1e-5))), 0.0), 6.0);
		col += vec3(0.75, 0.80, 1.0) * flash * (0.08 + 1.6 * fa * (0.15 + dark + 0.5 * shelf)) * smoothstep(-0.05, 0.1, d.y);
	}
	col *= 1.0 - 0.55 * gloom * smoothstep(-0.1, 0.2, d.y);
	// fog and haze whiten the lower sky
	float hz = haze * (1.0 - smoothstep(0.0, 0.10 + 0.35 * haze, d.y));
	col = mix(col, haze_color * (0.03 + 0.97 * day), clamp(hz, 0.0, 1.0));
	if (!AT_CUBEMAP_PASS) col += mix(vec3(1.0, 0.96, 0.88), vec3(1.0, 0.55, 0.25), low) * sun_energy * 16.0 * smoothstep(0.99985, 0.99996, dot(d, L)) * (1.0 - cloud_alpha * 0.92) * (1.0 - hz);
	COLOR = col;
}
