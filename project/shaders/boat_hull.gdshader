// Boat hulls, decks, spars and fittings. The meshes carry only vertex colours (sRGB), so the surface type is read from
// the colour and the surface direction: gelcoat with a clear coat, matt non-skid, teak, carbon, bare metal, glass, antifouling.
shader_type spatial;
render_mode cull_disabled;
uniform vec3 nonskid_srgb = vec3(0.8, 0.8, 0.8);
uniform float antifoul = 0.0;        // 1: the class has bottom paint (matt below the waterline)
uniform float tint_strength = 0.0;   // race marks: multiply white-based meshes by tint
uniform vec3 tint : source_color = vec3(1.0);
// The owner's paint (the player's boat): a stripe under the sheer and her name on the transom and both quarters. The
// paint follows the hull itself - it is placed from the boat's own lines (frame) and only lands on hull-coloured topsides.
uniform vec3 hull_srgb = vec3(-1.0);                 // the hull colour as the mesh carries it; below zero: none of this applies
uniform vec4 stripe_col : source_color = vec4(0.0);  // alpha 0: no stripe
uniform sampler2D name_tex : filter_linear_mipmap_anisotropic, repeat_disable;
uniform float name_on = 0.0;
uniform float name_aspect = 6.0;                     // the lettering's width over its height
uniform vec3 name_col : source_color = vec3(0.05, 0.08, 0.16);
uniform float frame[9];                              // stern z, bow z, sheer at stations 0, 1/4, 1/2, 3/4, 1 (transom to bow), half-beam at the transom and just ahead of it
varying vec3 lp;
varying vec3 ln;

// (interpolated colours can dip below zero at triangle edges: clamp before the power curve, or the pixel goes NaN)
vec3 lin(vec3 c0) { vec3 c = clamp(c0, vec3(0.0), vec3(1.0)); return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)); }
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }

void vertex() { lp = VERTEX; ln = NORMAL; }

float sheer_at(float z) {
	float t = clamp((z - frame[0]) / (frame[1] - frame[0]), 0.0, 1.0) * 4.0;
	int i = int(min(floor(t), 3.0));
	return mix(frame[2 + i], frame[3 + i], t - float(i));
}
float band(float x, float lo, float hi) { float w = max(fwidth(x), 1e-5); return smoothstep(lo - w, lo + w, x) * (1.0 - smoothstep(hi - w, hi + w, x)); }

void fragment() {
	vec3 s = clamp(COLOR.rgb, vec3(0.0), vec3(1.0));
	vec3 c = lin(s);
	float lum = dot(s, vec3(0.299, 0.587, 0.114));
	float sat = max(s.r, max(s.g, s.b)) - min(s.r, min(s.g, s.b));
	float px = length(fwidth(lp));                       // metres per pixel: fades fine patterns with distance
	float fine = 1.0 - smoothstep(0.004, 0.02, px);
	float rough = 0.22; float metal = 0.0; float cc = 0.7; float ccr = 0.12; float spec = 0.5;
	float up = smoothstep(0.55, 0.8, ln.y);
	float ns = (1.0 - smoothstep(0.012, 0.035, distance(s, nonskid_srgb))) * up;
	bool teak = s.r > s.g * 1.12 && s.g > s.b * 1.15 && lum > 0.22 && lum < 0.7 && sat < 0.42;
	bool carbon = lum < 0.16 && sat < 0.06;
	bool glass = lum < 0.3 && s.b > s.r + 0.025 && sat < 0.2;
	bool bare = sat < 0.075 && lum > 0.5 && lum < 0.86 && ns < 0.5;
	if (ns > 0.5) {                                          // moulded non-skid: matt, a raised diamond pattern with a fine grain in it
		float g = hash(floor(lp.xz * 220.0));
		vec2 d = vec2(lp.x + lp.z, lp.x - lp.z) / 0.011;
		vec2 f = abs(fract(d) - 0.5);
		float groove = smoothstep(0.36, 0.48, max(f.x, f.y)) * (1.0 - smoothstep(0.0015, 0.006, px));
		c *= (1.0 - 0.10 * g * fine) * (1.0 - 0.22 * groove); rough = 0.9; cc = 0.0; spec = 0.3;
	} else if (teak) {                                       // oiled wood: planks along the boat, a little grain
		float plank = smoothstep(0.42, 0.5, abs(fract(lp.x / 0.055) - 0.5));
		float grain = hash(vec2(floor(lp.x / 0.055), floor(lp.z * 40.0)));
		c *= (1.0 - 0.35 * plank * fine) * (0.92 + 0.16 * grain * fine); rough = 0.62; cc = 0.15; ccr = 0.3;
	} else if (glass) {
		rough = 0.12; cc = 1.0; ccr = 0.1; spec = 0.8; c *= 0.6;
	} else if (carbon) {                                     // clear-coated carbon: a 2x2 twill weave close up
		vec2 w = floor(vec2(lp.z + lp.x, lp.y - lp.x * 0.5) * 260.0);
		float tw = mod(w.x + w.y, 2.0);
		c = c * (0.75 + 0.6 * tw * fine) + vec3(0.004); rough = 0.28; cc = 0.9; ccr = 0.12; spec = 0.6;
	} else if (bare) {                                       // anodised aluminium, stainless
		metal = 0.85; rough = 0.3; cc = 0.0;
	} else if (antifoul > 0.5 && lp.y < -0.015 && ln.y < 0.3) {
		rough = 0.6; cc = 0.1;
	}
	// ---- the hull's own paintwork ----
	bool hullc = hull_srgb.r >= 0.0 && distance(s, hull_srgb) < 0.016;
	bool outside = FRONT_FACING || abs(ln.y) < 0.9;
	if (hullc && outside && frame[1] != frame[0]) {
		// (whatever colour she is painted, a hull is gelcoat: a grey one is not bare metal, a black one not carbon, a navy one not glass)
		if (ns < 0.5) { c = lin(s); rough = 0.22; metal = 0.0; cc = 0.7; ccr = 0.12; spec = 0.5; if (antifoul > 0.5 && lp.y < -0.015 && ln.y < 0.3) { rough = 0.6; cc = 0.1; } }
		float L = abs(frame[1] - frame[0]);
		float sh = sheer_at(lp.z), fb = max(frame[4], 0.12);
		// (which panel this is comes from the face itself: the smoothed normals at the transom's corners lean sideways,
		// and the stripe crept round onto the transom in ragged triangles)
		vec3 gn = normalize(cross(dFdx(lp), dFdy(lp)));
		bool side = abs(gn.x) > 0.3 && abs(gn.z) < 0.6 && abs(gn.y) < 0.8 && ln.x * lp.x > 0.0;
		bool stern = abs(gn.z) > 0.8 && lp.z > frame[0] - 0.12 * L;
		float drop = sh - lp.y;
		if (side && lp.y > 0.0) {
			// a rubbing strake along the gunwale, and gelcoat that is not a mirror: a faint orange-peel in the gloss
			float rail = band(drop, -0.01, clamp(0.035 * fb, 0.008, 0.022));
			c = mix(c, c * 0.55 + vec3(0.01), rail * 0.8); rough = mix(rough, 0.55, rail); cc *= 1.0 - rail;
			ccr += 0.05 * hash(floor(lp.zy * 90.0)) * fine;
			// the waterline: a soft tide mark where she sits
			c *= 1.0 - 0.10 * (1.0 - smoothstep(0.0, 0.035, lp.y));
			if (stripe_col.a > 0.0) {
				float a0 = 0.11 * fb + 0.012, w = clamp(0.085 * fb, 0.018, 0.075);
				float st = band(drop, a0, a0 + w) * stripe_col.a;
				// (a pin line under it, as painted stripes have)
				float pin = band(drop, a0 + w * 1.35, a0 + w * 1.6) * stripe_col.a * step(0.3, fb);
				c = mix(c, stripe_col.rgb, max(st, pin));
			}
		}
		if (name_on > 0.5) {
			float a = 0.0;
			if (side) {                                          // on each quarter, reading the right way round from either side
				float h = clamp(0.34 * frame[2], 0.05, 0.30), len = min(h * name_aspect, 0.36 * L);
				h = len / name_aspect;
				float z1 = frame[0] - 0.045 * L - 0.04, yc = 0.47 * (frame[2] - (stripe_col.a > 0.0 ? 0.16 * fb : 0.0));
				float u = lp.x > 0.0 ? (z1 - lp.z) / len : (lp.z - (z1 - len)) / len;
				float v = 0.5 - (lp.y - yc) / h;
				if (u > 0.0 && u < 1.0 && v > 0.0 && v < 1.0) a = texture(name_tex, vec2(u, v)).r;
			} else if (stern) {                                  // and across the transom
				float h = clamp(0.42 * frame[2], 0.04, 0.30), wd = min(h * name_aspect, 1.5 * frame[7]);
				h = wd / name_aspect;
				float u = lp.x / wd + 0.5, v = 0.5 - (lp.y - 0.56 * frame[2]) / h;
				if (u > 0.0 && u < 1.0 && v > 0.0 && v < 1.0) a = texture(name_tex, vec2(u, v)).r;
			}
			c = mix(c, name_col, a);
		}
	}
	if (!FRONT_FACING) { cc = 0.0; rough = max(rough, 0.5); }
	ALBEDO = clamp(mix(c, c * tint, tint_strength), vec3(0.0), vec3(1.0));
	ROUGHNESS = rough; METALLIC = metal; SPECULAR = spec;
	CLEARCOAT = cc; CLEARCOAT_ROUGHNESS = ccr;
}
