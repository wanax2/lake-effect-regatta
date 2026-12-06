// Terrain. Per vertex the builder gives ground-cover weights (COLOR: forest floor, dry field, sand, paved/stony;
// UV: metres from the shoreline, lawn). Rock, shale cliffs, the stony water's edge and the lake bed come from the
// slope and height per pixel, so cliffs keep their shape between vertices and nothing stripes.
shader_type spatial;
render_mode cull_back;
uniform sampler2D detail : repeat_enable, filter_linear_mipmap_anisotropic;
uniform sampler2D detail_n : hint_normal, repeat_enable, filter_linear_mipmap_anisotropic;
uniform vec4 hole = vec4(0.0);          // leave out the area a finer level covers (min x, min z, max x, max z)
uniform float canopy = 0.0;             // 1 on the far levels: woods are drawn as a canopy surface
uniform float sim_time = 0.0;
uniform vec3 sun_dir = vec3(0.3, 0.8, 0.3);
uniform float wetness = 0.0;            // rain darkens the ground
uniform vec3 grass_col : source_color = vec3(0.29, 0.39, 0.19);
uniform vec3 lawn_col : source_color = vec3(0.31, 0.44, 0.20);
uniform vec3 field_col : source_color = vec3(0.56, 0.54, 0.32);
uniform vec3 forest_col : source_color = vec3(0.16, 0.26, 0.12);
uniform vec3 floor_col : source_color = vec3(0.30, 0.27, 0.17);
uniform vec3 sand_col : source_color = vec3(0.78, 0.71, 0.54);
uniform vec3 rock_col : source_color = vec3(0.47, 0.45, 0.41);
uniform vec3 shale_col : source_color = vec3(0.42, 0.39, 0.36);
uniform vec3 paved_col : source_color = vec3(0.55, 0.54, 0.51);
uniform vec3 bed_col : source_color = vec3(0.42, 0.44, 0.35);
varying vec3 v_world;
varying vec3 v_nrm;

// (far away a triangle can be smaller than the precision of the screen-space derivatives: a zero cross product must not become NaN,
// which the glow pass would spread into a white blob)
vec3 safe_dir(vec3 v, vec3 fallback) { float l = dot(v, v); return l > 1e-24 ? v * inversesqrt(l) : fallback; }
void vertex() { v_world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz; v_nrm = NORMAL; }

void fragment() {
	if (hole.z > hole.x && v_world.x > hole.x && v_world.x < hole.z && v_world.z > hole.y && v_world.z < hole.w) discard;
	vec2 p = v_world.xz;
	float h = v_world.y;
	float dist = length(VERTEX);
	float n1 = texture(detail, p * 0.045).r, n2 = texture(detail, p * 0.006 + 0.4).r, n3 = texture(detail, p * 0.31 + 0.7).r, n4 = texture(detail, p * 0.0011 + 0.13).r;
	float fine = 1.0 - smoothstep(40.0, 260.0, dist);
	vec3 n = safe_dir(v_nrm, vec3(0.0, 1.0, 0.0));
	// the slope of the triangle itself decides what is rock: a cliff face is rock from top to bottom, whatever its corners say
	vec3 ng = safe_dir(cross(dFdy(v_world), dFdx(v_world)), n);
	if (ng.y < 0.0) ng = -ng;
	float steep = max(1.0 - ng.y, 1.0 - n.y);      // 0 flat .. 1 vertical
	float w_forest = COLOR.r, w_field = COLOR.g, w_sand = COLOR.b, w_paved = COLOR.a, shore = UV.x, w_lawn = UV.y;
	// vegetated ground
	vec3 grass = grass_col * (0.78 + 0.5 * n2) * (0.85 + 0.3 * n1);
	grass = mix(grass, grass * vec3(1.12, 1.02, 0.72), smoothstep(0.55, 0.8, n4));       // drier sweeps
	// open country is not one green: rough meadow goes yellow-green or blue-green in patches a few hundred metres across
	grass *= mix(vec3(1.14, 1.05, 0.78), vec3(0.80, 0.94, 1.02), smoothstep(0.32, 0.68, texture(detail, p * 0.0023 + 0.61).r));
	grass *= 0.80 + 0.32 * smoothstep(0.2, 0.8, texture(detail, p * 0.011 + 0.27).r);   // clumps and hollows a few tens of metres across
	vec3 c = grass;
	c = mix(c, lawn_col * (0.9 + 0.2 * n1), clamp(w_lawn, 0.0, 1.0));
	// farmland as a patchwork of fields (a cell grid bent by noise): each field its own crop - hay, green crop, stubble,
	// ploughed earth - with rows along it close in
	vec2 fq = p / 140.0 + vec2(texture(detail, p * 0.0017).r, texture(detail, p * 0.0017 + 0.5).r) * 1.4;
	vec2 fid = floor(fq), ff = fract(fq);
	float fr = fract(sin(dot(fid, vec2(12.9898, 78.233))) * 43758.5453);
	vec3 crop = fr < 0.30 ? field_col : (fr < 0.58 ? vec3(0.30, 0.40, 0.17) : (fr < 0.80 ? vec3(0.66, 0.60, 0.40) : vec3(0.40, 0.31, 0.22)));
	float rows = 0.92 + 0.16 * sin(dot(p, fr < 0.5 ? vec2(0.9, 0.35) : vec2(-0.35, 0.9)) * 1.0 + n2 * 3.0) * fine;
	float hedge = 1.0 - 0.25 * (1.0 - smoothstep(0.0, 0.03, min(min(ff.x, 1.0 - ff.x), min(ff.y, 1.0 - ff.y))));   // the field margins
	c = mix(c, crop * (0.85 + 0.3 * n2) * rows * hedge, clamp(w_field, 0.0, 1.0));
	vec3 woods = mix(floor_col, forest_col, max(canopy, 0.35 + 0.3 * n1)) * (0.70 + 0.6 * n2) * (0.82 + 0.36 * n3 * mix(1.0, 0.4, fine));
	c = mix(c, woods, clamp(w_forest, 0.0, 1.0));
	c = mix(c, paved_col * (0.85 + 0.3 * n1), clamp(w_paved, 0.0, 1.0));
	float rough = 0.93;
	// sand: mapped beaches and the narrow strand
	float sandy = clamp(w_sand, 0.0, 1.0);
	// the water's edge: stones and wet gravel on the last few metres
	float edge = (1.0 - smoothstep(3.0, 9.0 + 6.0 * n1, shore)) * (1.0 - smoothstep(0.9, 2.2, h)) * (1.0 - sandy) * (1.0 - canopy);
	vec3 stones = mix(vec3(0.34, 0.33, 0.31), vec3(0.56, 0.54, 0.50), n3) * (0.8 + 0.4 * n1);
	c = mix(c, stones, edge * 0.85);
	c = mix(c, sand_col * (0.88 + 0.24 * n1) * (0.94 + 0.12 * n3), sandy);
	// rock on steep ground; shale in thin beds where it is nearly a cliff
	float rocky = smoothstep(0.20, 0.42, steep + (n1 - 0.5) * 0.10) * (1.0 - 0.6 * canopy);
	float hb = h + (n2 - 0.5) * 5.0 + (n4 - 0.5) * 9.0;                              // beds dip and wander along the face
	float beds = smoothstep(0.25, 0.75, 0.5 + 0.5 * sin(hb * 1.15 + n1 * 2.0));
	float beds2 = 0.5 + 0.5 * sin(hb * 5.3 + n1 * 5.0 + n3 * 3.0);
	float along = texture(detail, vec2(p.x + p.y, h * 3.0) * 0.02).r;              // vertical joints and scree streaks
	vec3 cliff = mix(shale_col, rock_col, 0.30 + 0.70 * n2) * (0.80 + 0.22 * beds + 0.10 * beds2 * fine) * (0.80 + 0.4 * along) * (0.9 + 0.2 * n3);
	cliff = mix(cliff, cliff * vec3(1.08, 0.98, 0.84), smoothstep(0.5, 0.9, n4));        // weathered, iron-stained faces
	c = mix(c, cliff, rocky);
	rough = mix(rough, 0.82, rocky);
	// wet band just above the water
	float wet = (1.0 - smoothstep(0.05, 0.45, h)) * step(0.0, h) + wetness * 0.6;
	c *= 1.0 - 0.38 * clamp(wet, 0.0, 1.0);
	rough = mix(rough, 0.45, clamp(wet, 0.0, 1.0) * 0.8);
	// the lake bed: stones and sand going to silt, with sunlight caustics in the shallows
	if (h < 0.0) {
		float deep = 1.0 - exp(h / 3.0);
		vec3 bed = mix(mix(sand_col * 0.8, stones, 0.45 + 0.4 * n1), bed_col * (0.7 + 0.5 * n2), smoothstep(0.0, 0.7, deep));
		bed = mix(bed, cliff * 0.8, rocky);
		vec2 cuv = p * 0.23 + vec2(sim_time * 0.035, sim_time * 0.021);
		float ca = texture(detail, cuv).r, cb = texture(detail, cuv * 1.37 - vec2(sim_time * 0.05, 0.0) + 0.5).r;
		float caustic = pow(1.0 - abs(ca - cb) * 2.6, 6.0);
		bed *= 1.0 + 0.9 * clamp(caustic, 0.0, 1.0) * exp(h / 2.5) * smoothstep(-0.02, -0.25, h) * smoothstep(0.0, 0.3, sun_dir.y) * fine;
		c = mix(bed, c, smoothstep(-0.25, 0.0, h));
		rough = 0.9;
	}
	// detail normal close in (grass tufts, stones, rock faces)
	vec2 dn = texture(detail_n, p * 0.11).xy * 2.0 - 1.0;
	vec2 dn2 = texture(detail_n, p * 0.9 + 0.3).xy * 2.0 - 1.0;
	float bump = (0.20 + 0.75 * rocky + 0.35 * edge) * (1.0 - smoothstep(150.0, 900.0, dist));
	n = safe_dir(mix(n, ng, rocky * 0.5), n);
	n = safe_dir(n + vec3(dn.x, 0.0, dn.y) * bump + vec3(dn2.x, 0.0, dn2.y) * bump * 0.5 * fine, n);
	NORMAL = safe_dir((VIEW_MATRIX * vec4(n, 0.0)).xyz, vec3(0.0, 0.0, 1.0));
	ALBEDO = c;
	ROUGHNESS = rough;
	SPECULAR = 0.25;
}
