// Sails, telltales and the small moving parts of the rig. The mesh is rebuilt by the simulation library (camber, twist,
// luffing, flogging), so this shader only dresses it: cloth type, seams and panels, tapes and corner patches, the sun
// showing through the cloth. Colour alpha = vertex kind: 0.2 main, 0.4 jib, 0.6 spinnaker, 0.8 thin flat parts, 1 solid.
shader_type spatial;
render_mode cull_disabled, diffuse_burley, shadows_disabled;
uniform int cloth_type = 0;          // 0 dacron, 1 laminate, 2 dark (carbon / aramid), 3 mylar
uniform bool has_window = false;     // a clear panel low in the mainsail (dinghies)
uniform int stripe_n = 0;             // class sail stripes (Sunfish, Hobie): colours and layout
uniform int stripe_mode = 0;          // 0 diagonal (sloop main), 1 vertical (cat main), 2 lateen
uniform vec3 stripe_col[4];           // sRGB
varying float kind;

// (interpolated colours can dip below zero at triangle edges: clamp before the power curve, or the pixel goes NaN)
vec3 lin(vec3 c0) { vec3 c = clamp(c0, vec3(0.0), vec3(1.0)); return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)); }
float hash1(float p) { return fract(sin(p * 127.1) * 43758.5453); }
float line(float x, float w) { float d = abs(fract(x) - 0.5); return 1.0 - smoothstep(w, w * 2.0 + 0.5 * fwidth(x), d); }

void vertex() { kind = COLOR.a; }

void fragment() {
	vec3 s = clamp(COLOR.rgb, vec3(0.0), vec3(1.0));
	vec3 c = lin(s);
	if (kind > 0.9) {                                   // spars, sheets, wind vane
		float sat = max(s.r, max(s.g, s.b)) - min(s.r, min(s.g, s.b));
		ALBEDO = c; ROUGHNESS = 0.4; METALLIC = sat < 0.07 && s.g > 0.6 ? 0.8 : 0.0;
	} else if (kind > 0.7) {                            // numbers, insignia, battens, telltales
		ALBEDO = c; ROUGHNESS = 0.75; SPECULAR = 0.2; BACKLIGHT = c * 0.25;
	} else {
		float u = UV.x; float v = UV.y;
		bool kite = kind > 0.5;
		bool isjib = kind > 0.3 && !kite;
		float seam = 0.0; float rough = 0.7; float trans = 0.45; float spec = 0.35;
		float patch = 0.0;
		// corner reinforcements: clew, tack, head
		float dc = length(vec2((1.0 - u) * 0.9, v)); float dt = length(vec2(u * 0.9, v)); float dh = length(vec2(u * 0.6, (1.0 - v) * 1.6));
		patch = max(max(1.0 - smoothstep(0.07, 0.085, dc), 1.0 - smoothstep(0.05, 0.062, dt)), 1.0 - smoothstep(0.07, 0.085, dh));
		float tape = max(1.0 - smoothstep(0.012, 0.018, u), max(smoothstep(0.984, 0.99, u), 1.0 - smoothstep(0.008, 0.012, v)));
		if (kite) {                                       // nylon: tri-radial panels and a fine ripstop grid
			float a = atan(v, abs(u - 0.5) + 0.02);
			seam = 0.7 * max(line(a * 3.2, 0.008), max(line(v * 2.0 + 0.24, 0.004), line(u * 6.0, 0.004) * step(0.12, v) * step(v, 0.86)));
			float rip = max(line(u * 160.0, 0.04), line(v * 160.0, 0.04)) * (1.0 - smoothstep(0.0015, 0.006, fwidth(u) * 4.0));
			c *= 1.0 - 0.025 * rip;
			rough = 0.42; trans = 0.75; spec = 0.45; patch *= 0.5;
		} else if (cloth_type == 0) {                     // cross-cut dacron: horizontal panels, a little weave sheen
			float n = isjib ? 7.0 : 9.0;
			float pv = v * n + u * 0.5;
			seam = line(pv, 0.012);
			// no two panels are cut from quite the same cloth, the seams are sewn (a zig-zag row either side), and close to
			// there is a weave in it
			c *= 0.975 + 0.05 * hash1(floor(pv + 0.5));
			float close = 1.0 - smoothstep(0.0006, 0.0025, fwidth(u));
			float sd = abs(fract(pv) - 0.5);
			seam = max(seam, 0.8 * close * (1.0 - smoothstep(0.004, 0.008, abs(sd - 0.035))) * step(0.5, fract(u * 260.0 + step(0.5, fract(pv)) * 0.5)));
			c *= 1.0 + 0.035 * sin(u * 2600.0) * sin(v * 3900.0) * (1.0 - smoothstep(0.0002, 0.0008, fwidth(u)));
			rough = 0.72; trans = 0.42;
		} else {                                          // laminates: load-path yarns fanning out of the corners, film gloss
			float a1 = atan(v, 1.0 - u + 0.02); float a2 = atan(1.0 - v, u + 0.02);
			float yarn = max(line(a1 * 22.0, 0.05), line(a2 * 16.0, 0.05)) * (1.0 - smoothstep(0.001, 0.006, fwidth(a1)));
			seam = max(line(v * 5.0 + u * 0.3, 0.008), 0.35 * yarn);
			rough = cloth_type == 3 ? 0.25 : 0.3; spec = 0.6;
			trans = cloth_type == 1 ? 0.22 : cloth_type == 2 ? 0.07 : 0.5;
		}
		if (stripe_n > 0 && !kite) {
			float k; int per = 2;
			if (stripe_mode == 2) { k = (u * (1.0 - v) + v * 0.35) * 9.0; per = 3; }
			else if (isjib) k = u * 4.0;
			else if (stripe_mode == 1) k = u * 6.0;
			else k = (u * 0.6 + v * 0.8) * 4.0;
			int ki = int(floor(k));
			if (ki % per == 1) c = lin(stripe_col[(ki / per) % stripe_n]);
		}
		float window = has_window && kind < 0.3 && u > 0.18 && u < 0.42 && v > 0.1 && v < 0.24 ? 1.0 : 0.0;
		vec3 tapec = cloth_type == 2 ? c * 1.6 + 0.02 : mix(c, vec3(0.9), 0.5);
		vec3 col = c * (1.0 - 0.16 * seam) * (1.0 - 0.07 * patch);
		col = mix(col, tapec, tape * (kite ? 0.4 : 0.85));
		if (window > 0.5) { col = vec3(0.35, 0.46, 0.55); rough = 0.15; spec = 0.8; trans = 0.9; seam = 0.0; patch = 0.0; }
		ALBEDO = col; ROUGHNESS = rough; SPECULAR = spec;
		BACKLIGHT = col * trans * (1.0 - 0.45 * max(seam, max(patch, tape)));
	}
}
