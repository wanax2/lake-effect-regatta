// Boat hulls, decks, spars and fittings. The meshes carry only vertex colours (sRGB), so the surface type is read from
// the colour and the surface direction: gelcoat with a clear coat, matt non-skid, teak, carbon, bare metal, glass, antifouling.
shader_type spatial;
render_mode cull_disabled;
uniform vec3 nonskid_srgb = vec3(0.8, 0.8, 0.8);
uniform float antifoul = 0.0;        // 1: the class has bottom paint (matt below the waterline)
uniform float tint_strength = 0.0;   // race marks: multiply white-based meshes by tint
uniform vec3 tint : source_color = vec3(1.0);
varying vec3 lp;
varying vec3 ln;

// (interpolated colours can dip below zero at triangle edges: clamp before the power curve, or the pixel goes NaN)
vec3 lin(vec3 c0) { vec3 c = clamp(c0, vec3(0.0), vec3(1.0)); return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)); }
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }

void vertex() { lp = VERTEX; ln = NORMAL; }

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
	if (ns > 0.5) {                                          // moulded non-skid: matt, with a fine diamond grain
		float g = hash(floor(lp.xz * 220.0));
		c *= 1.0 - 0.10 * g * fine; rough = 0.9; cc = 0.0; spec = 0.3;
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
	if (!FRONT_FACING) { cc = 0.0; rough = max(rough, 0.5); }
	ALBEDO = clamp(mix(c, c * tint, tint_strength), vec3(0.0), vec3(1.0));
	ROUGHNESS = rough; METALLIC = metal; SPECULAR = spec;
	CLEARCOAT = cc; CLEARCOAT_ROUGHNESS = ccr;
}
