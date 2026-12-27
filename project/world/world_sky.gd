extends Node3D



var world: Node3D
var env: Environment
var sky_mat: ShaderMaterial
var sun: DirectionalLight3D
var moon: DirectionalLight3D
var bolt_light: DirectionalLight3D
var rain: GPUParticles3D
var rain_mat: StandardMaterial3D
var compat: = RenderingServer.get_current_rendering_method() == "gl_compatibility"
var fog_quad: MeshInstance3D
var fog_mat: ShaderMaterial
var fog_img: Image
var fog_tex: ImageTexture
var fog_t: = 1000000000.0
var light_dir: = Vector3(0.3, 0.8, 0.3)
var light_color: = Vector3.ONE
var sun_dir: = Vector3(0.3, 0.8, 0.3)
var _dev_sun: PackedFloat64Array = OS.get_environment("LFX_SUN").split_floats(",", false)
var day_amount: = 1.0
var night_amount: = 0.0
var cloud_drift: = Vector2.ZERO
var q: Dictionary = {}
var base_cloud: = 0.0
const FOG_N: = 64
const FOG_SIZE: = 16000.0

func setup(w: Node3D, opts: Dictionary) -> void :
	world = w
	base_cloud = float(opts.get("cloud", 0.0))
	sky_mat = ShaderMaterial.new();sky_mat.shader = load("res://shaders/sky.gdshader")
	sky_mat.set_shader_parameter("cloud_noise", w.noise_tex(512, 0.006, false, 7))
	var sky: = Sky.new();sky.sky_material = sky_mat;sky.radiance_size = Sky.RADIANCE_SIZE_256;sky.process_mode = Sky.PROCESS_MODE_REALTIME
	env = Environment.new()
	env.background_mode = Environment.BG_SKY;env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY;env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_ACES;env.tonemap_white = 6.0
	if OS.get_environment("LFX_TM") == "agx": env.tonemap_mode = Environment.TONE_MAPPER_AGX
	env.ssao_radius = 1.2;env.ssao_intensity = 1.8;env.ssao_power = 1.4
	env.glow_intensity = 0.35;env.glow_bloom = 0.05;env.glow_hdr_threshold = 1.4
	env.fog_enabled = true;env.fog_density = 4.5e-05;env.fog_aerial_perspective = 0.85;env.fog_sky_affect = 0.0;env.fog_sun_scatter = 0.15
	env.adjustment_enabled = true;env.adjustment_saturation = 1.06;env.adjustment_contrast = 1.04
	env.volumetric_fog_density = 0.0;env.volumetric_fog_length = 320.0;env.volumetric_fog_anisotropy = 0.6;env.volumetric_fog_sky_affect = 0.0
	var we: = WorldEnvironment.new();we.environment = env;add_child(we)
	sun = DirectionalLight3D.new();sun.shadow_enabled = true
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS;sun.directional_shadow_max_distance = 260.0
	sun.directional_shadow_split_1 = 0.06;sun.directional_shadow_split_2 = 0.18;sun.directional_shadow_split_3 = 0.45;sun.directional_shadow_blend_splits = true
	sun.shadow_bias = 0.03;sun.shadow_normal_bias = 1.2;sun.shadow_blur = 1.2
	add_child(sun)
	moon = DirectionalLight3D.new();moon.shadow_enabled = false;moon.light_color = Color(0.62, 0.72, 1.0);moon.light_energy = 0.0;moon.sky_mode = DirectionalLight3D.SKY_MODE_LIGHT_ONLY
	add_child(moon)
	bolt_light = DirectionalLight3D.new();bolt_light.shadow_enabled = false;bolt_light.light_color = Color(0.8, 0.85, 1.0);bolt_light.light_energy = 0.0;bolt_light.sky_mode = DirectionalLight3D.SKY_MODE_LIGHT_ONLY
	add_child(bolt_light)
	sun.sky_mode = DirectionalLight3D.SKY_MODE_LIGHT_ONLY
	_build_rain()
	_build_fog()

func _build_rain() -> void :
	rain = GPUParticles3D.new();rain.amount = 9000;rain.lifetime = 0.9;rain.preprocess = 0.9;rain.local_coords = false;rain.emitting = false
	rain.visibility_aabb = AABB(Vector3(-40, -30, -40), Vector3(80, 60, 80));rain.transform_align = GPUParticles3D.TRANSFORM_ALIGN_Y_TO_VELOCITY
	var pm: = ParticleProcessMaterial.new()
	pm.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX;pm.emission_box_extents = Vector3(26, 1.0, 26)
	pm.direction = Vector3(0, -1, 0);pm.spread = 2.0;pm.initial_velocity_min = 17.0;pm.initial_velocity_max = 22.0;pm.gravity = Vector3(0, -6, 0)
	rain.process_material = pm
	var qm: = QuadMesh.new();qm.size = Vector2(0.011, 0.5)
	rain_mat = StandardMaterial3D.new();rain_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED;rain_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	rain_mat.albedo_color = Color(0.8, 0.85, 0.92, 0.32);rain_mat.cull_mode = BaseMaterial3D.CULL_DISABLED;rain_mat.render_priority = 7
	rain_mat.disable_receive_shadows = true;rain_mat.disable_fog = true
	qm.material = rain_mat;rain.draw_pass_1 = qm;rain.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(rain)

func _build_fog() -> void :
	fog_mat = ShaderMaterial.new();fog_mat.shader = load("res://shaders/world_fog.gdshader");fog_mat.render_priority = 5
	fog_img = Image.create(FOG_N, FOG_N, false, Image.FORMAT_RF);fog_img.fill(Color(0, 0, 0))
	fog_tex = ImageTexture.create_from_image(fog_img);fog_mat.set_shader_parameter("field", fog_tex)
	var qm: = QuadMesh.new();qm.size = Vector2(2, 2);qm.custom_aabb = AABB(Vector3(-100000.0, -100000.0, -100000.0), Vector3(200000.0, 200000.0, 200000.0))
	fog_quad = MeshInstance3D.new();fog_quad.mesh = qm;fog_quad.material_override = fog_mat;fog_quad.visible = false
	fog_quad.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF;fog_quad.extra_cull_margin = 16000.0
	add_child(fog_quad)

func apply_quality(quality: Dictionary) -> void :
	q = quality
	var sh: int = q.get("shadows", 2)
	sun.shadow_enabled = sh > 0
	var size: int = [1024, 2048, 2048, 4096][clampi(sh, 0, 3)]
	RenderingServer.directional_shadow_atlas_set_size(size, true)
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS if sh <= 1 else DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
	sun.directional_shadow_max_distance = [80.0, 140.0, 260.0, 420.0][clampi(sh, 0, 3)]
	RenderingServer.directional_soft_shadow_filter_set_quality([RenderingServer.SHADOW_QUALITY_HARD, RenderingServer.SHADOW_QUALITY_SOFT_LOW, RenderingServer.SHADOW_QUALITY_SOFT_MEDIUM, RenderingServer.SHADOW_QUALITY_SOFT_HIGH][clampi(sh, 0, 3)])
	env.ssao_enabled = bool(q.get("ssao", true))
	env.glow_enabled = bool(q.get("glow", true))
	env.volumetric_fog_enabled = bool(q.get("volumetrics", false))
	fog_mat.set_shader_parameter("steps", 8 if sh <= 1 else 14)
	rain.amount = 4000 if sh <= 1 else 9000
	var vp: = get_viewport()
	if vp:
		vp.msaa_3d = [Viewport.MSAA_DISABLED, Viewport.MSAA_2X, Viewport.MSAA_4X][clampi(int(q.get("msaa", 1)), 0, 2)]
		vp.use_taa = bool(q.get("taa", false))
		if RenderingServer.get_current_rendering_method() != "gl_compatibility":
			vp.screen_space_aa = Viewport.SCREEN_SPACE_AA_FXAA if bool(q.get("fxaa", true)) else Viewport.SCREEN_SPACE_AA_DISABLED
		var sc: float = q.get("scale", 1.0)
		vp.scaling_3d_mode = Viewport.SCALING_3D_MODE_FSR if sc < 0.999 else Viewport.SCALING_3D_MODE_BILINEAR
		vp.scaling_3d_scale = clamp(sc, 0.5, 1.0)



var bolt: MeshInstance3D
var bolt_mesh: ImmediateMesh
var bolt_mat: StandardMaterial3D
var bolt_serial: = -1
var bolt_on: = false

func _bolt_path(from: Vector3, to: Vector3, n: int, wander: float, rs: Array) -> PackedVector3Array:
	var pts: = PackedVector3Array(); var off: = Vector3.ZERO
	for i in n + 1:
		var f: = float(i) / n
		rs[0] = (int(rs[0]) * 1103515245 + 12345) & 2147483647; var a: = float(int(rs[0]) >> 8 & 65535) / 65535.0 - 0.5
		rs[0] = (int(rs[0]) * 1103515245 + 12345) & 2147483647; var b: = float(int(rs[0]) >> 8 & 65535) / 65535.0 - 0.5
		off = off * 0.72 + Vector3(a, 0.0, b) * wander
		pts.push_back(from.lerp(to, f) + off * sin(f * PI) + Vector3(a, 0, b) * wander * 0.25)
	return pts

func _update_bolt(flash: float, fp: Vector3, serial: int, cp: Vector3) -> void :
	if bolt == null:
		bolt_mesh = ImmediateMesh.new();bolt = MeshInstance3D.new();bolt.mesh = bolt_mesh;bolt.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		bolt_mat = StandardMaterial3D.new();bolt_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED;bolt_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		bolt_mat.blend_mode = BaseMaterial3D.BLEND_MODE_ADD;bolt_mat.cull_mode = BaseMaterial3D.CULL_DISABLED;bolt_mat.disable_fog = true;bolt_mat.vertex_color_use_as_albedo = true
		bolt.material_override = bolt_mat;bolt.custom_aabb = AABB(Vector3(-40000.0, -100, -40000.0), Vector3(80000.0, 4000, 80000.0));bolt.visible = false;add_child(bolt)
	if flash < 0.03:
		bolt.visible = false;bolt_on = false;return
	if not bolt_on or serial != bolt_serial:
		bolt_on = true;bolt_serial = serial
		bolt_mesh.clear_surfaces()
		if serial % 5 >= 3: bolt.visible = false;return
		var rs: = [serial * 7919 + 17]
		var foot: = Vector3(fp.x, 0.0, fp.z); var dist: = Vector2(fp.x - cp.x, fp.z - cp.z).length()
		var top: = foot + Vector3(sin(serial * 1.7) * 500.0, 1500.0, cos(serial * 2.3) * 500.0)
		var w: = maxf(2.0, dist * 0.0016)
		var view: = (foot - cp);view.y = 0.0;view = view.normalized() if view.length() > 1.0 else Vector3.FORWARD
		var side: = view.cross(Vector3.UP).normalized()
		bolt_mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
		var main: = _bolt_path(top, foot, 26, 55.0, rs)
		var paths: = [[main, w, 1.0]]
		for k in 3:
			var i0: = 5 + k * 6
			var d: = (main[i0 + 2] - main[i0]).normalized()
			var out: = (d + side * (0.9 if k % 2 == 0 else -0.9) + Vector3(0, -0.25, 0)).normalized()
			paths.append([_bolt_path(main[i0], main[i0] + out * (260.0 + 90.0 * k), 9, 28.0, rs), w * 0.45, 0.55])
		for pa in paths:
			var pts: PackedVector3Array = pa[0]; var pw: float = pa[1]; var br: float = pa[2]
			for layer in 2:
				var lw: = pw * (3.2 if layer == 0 else 1.0); var col: = Color(0.55, 0.65, 1.0, 0.22 * br) if layer == 0 else Color(1.0, 1.0, 1.0, br)
				for i in pts.size() - 1:
					var taper: = 1.0 if pa == paths[0] else 1.0 - float(i) / pts.size()
					var a: = pts[i]; var b: = pts[i + 1]; var sd: = (b - a).cross(view).normalized() * lw * maxf(0.25, taper)
					for q in [a - sd, a + sd, b + sd, a - sd, b + sd, b - sd]:
						bolt_mesh.surface_set_color(col);bolt_mesh.surface_add_vertex(q)
		bolt_mesh.surface_end()
		bolt.visible = true
	bolt_mat.albedo_color = Color(1, 1, 1, clampf(flash * 1.6, 0.0, 1.0))

func update(cam: Camera3D, dt: float, wx: Dictionary) -> void :
	var cp: = cam.global_position
	var t: float = wx.get("time", 0.0)
	var el: = deg_to_rad(float(wx.sun_elev)); var az: = deg_to_rad(float(wx.sun_az))
	if _dev_sun.size() == 2: az = deg_to_rad(_dev_sun[0]);el = deg_to_rad(_dev_sun[1])   # LFX_SUN=azimuth,elevation: put the sun where a test needs it
	sun_dir = Vector3(sin(az) * cos(el), sin(el), - cos(az) * cos(el))
	var cloud: float = max(float(wx.cloud), base_cloud)
	var gloom: float = wx.gloom
	var rain_now: float = wx.rain
	var sigma: float = wx.fog_sigma
	day_amount = smoothstep(-0.12, 0.25, sun_dir.y)
	night_amount = 1.0 - smoothstep(-0.14, 0.02, sun_dir.y)
	var low: float = 1.0 - smoothstep(0.0, 0.32, sun_dir.y)

	var moon_dir: = Vector3( - sun_dir.x, 0.0, - sun_dir.z).normalized() * 0.82 + Vector3(0, 0.57, 0)
	if moon_dir.length() < 0.6: moon_dir = Vector3(0.5, 0.6, 0.62)
	moon_dir = moon_dir.normalized()
	sun.look_at_from_position(sun_dir * 100.0, Vector3.ZERO, Vector3.UP if abs(sun_dir.y) < 0.99 else Vector3.FORWARD)
	moon.look_at_from_position(moon_dir * 100.0, Vector3.ZERO, Vector3.UP)
	var through: float = (1.0 - 0.55 * smoothstep(0.3, 1.0, cloud)) * (1.0 - 0.8 * gloom) * (1.0 - 0.5 * clamp(sigma * 700.0, 0.0, 1.0))
	sun.light_color = Color(1.0, 0.96, 0.9).lerp(Color(1.0, 0.56, 0.26), low)
	sun.light_energy = 1.6 * smoothstep(-0.03, 0.12, sun_dir.y) * through
	var sun_up: bool = sun.light_energy > 0.01
	sun.visible = sun_up

	sun.light_angular_distance = lerp(0.5, 6.0, smoothstep(0.5, 1.0, cloud))
	moon.light_energy = 0.3 * night_amount * (1.0 - 0.7 * cloud)
	moon.visible = moon.light_energy > 0.004
	if sun_up:
		light_dir = sun_dir;light_color = Vector3(sun.light_color.r, sun.light_color.g, sun.light_color.b) * sun.light_energy
	else:
		light_dir = moon_dir;light_color = Vector3(moon.light_color.r, moon.light_color.g, moon.light_color.b) * moon.light_energy

	var flash: float = wx.flash
	var fp: Vector3 = wx.flash_pos
	var fdir: = Vector2(fp.x - cp.x, fp.z - cp.z)
	if fdir.length() < 1.0: fdir = Vector2(0, 1)
	fdir = fdir.normalized()
	bolt_light.light_energy = flash * (0.5 + 0.9 * night_amount);bolt_light.visible = flash > 0.01
	if bolt_light.visible: bolt_light.look_at_from_position(Vector3(fdir.x, 0.8, fdir.y) * 100.0, Vector3.ZERO, Vector3.UP)
	if OS.get_environment("LFX_FLASH") != "":
		var fw: = - cam.global_transform.basis.z;fp = cp + Vector3(fw.x, 0.0, fw.z).normalized() * 3500.0 + Vector3(fw.z, 0.0, - fw.x) * 900.0
	_update_bolt(flash, fp, int(wx.get("flash_serial", 0)), cp)

	var twd: = deg_to_rad(float(wx.twd))
	cloud_drift += Vector2( - sin(twd), cos(twd)) * dt * (0.0006 + float(wx.tws) * 0.00012)
	sky_mat.set_shader_parameter("cloud_cover", cloud);sky_mat.set_shader_parameter("cloud_offset", cloud_drift)
	sky_mat.set_shader_parameter("sun_dir", sun_dir);sky_mat.set_shader_parameter("moon_dir", moon_dir)
	sky_mat.set_shader_parameter("sun_energy", through);sky_mat.set_shader_parameter("gloom", gloom)
	var fd: Vector2 = wx.front_dir
	sky_mat.set_shader_parameter("front", Vector4(fd.x, fd.y, float(wx.front_dist), max(1.0, float(wx.rain_width))))
	sky_mat.set_shader_parameter("squall", float(wx.squall) if bool(wx.front) else 0.0);sky_mat.set_shader_parameter("storm", 1.0 if bool(wx.storm) else 0.0)
	sky_mat.set_shader_parameter("flash", flash);sky_mat.set_shader_parameter("flash_dir", fdir)
	sky_mat.set_shader_parameter("star_turn", float(wx.clock) * 0.2618)
	var fc: Color = wx.fog_color
	var haze: float = clamp(sigma * 250.0 + rain_now * 0.7 + 0.25 * gloom, 0.0, 1.0)
	var murk: float = 1.0 - 0.62 * max(gloom, min(1.0, rain_now * 1.2))
	sky_mat.set_shader_parameter("haze", haze);sky_mat.set_shader_parameter("haze_color", Vector3(fc.r, fc.g, fc.b) * murk)

	var daylight: float = 0.03 + 0.97 * smoothstep(-0.1, 0.2, sun_dir.y)
	var skylight: float = 0.02 + 0.98 * smoothstep(-0.22, 0.08, sun_dir.y)
	var fogc: = Color(0.56, 0.68, 0.8).lerp(Color(0.8, 0.5, 0.32), low * 0.8).lerp(Color(0.45, 0.48, 0.52), max(smoothstep(0.5, 1.0, cloud), gloom)).lerp(Color(0.3, 0.38, 0.62), night_amount * 0.8)
	env.fog_light_color = Color(fogc.r, fogc.g, fogc.b) * skylight * (1.0 - 0.5 * gloom)
	env.fog_density = 4.5e-05 + 0.0005 * rain_now + 0.00012 * gloom
	env.fog_sky_affect = clamp(rain_now * 0.6, 0.0, 0.8)
	env.tonemap_exposure = lerp(1.0, 2.6, night_amount) * (1.0 + 0.15 * flash)
	env.ambient_light_energy = lerp(1.0, 1.6, night_amount) * (1.0 - 0.25 * gloom)
	if compat:   # the OpenGL fallback takes far less light from a dark sky than Forward+: a squall went black instead of grey
		env.tonemap_exposure *= (1.0 + 2.6 * gloom * (1.0 - night_amount)) * (1.0 + 2.0 * low * (1.0 - night_amount));env.ambient_light_energy = lerp(1.0, 1.6, night_amount) * (1.0 + 0.8 * maxf(gloom, low))   # (dusk and dawn went black the same way)
	if env.volumetric_fog_enabled:
		env.volumetric_fog_density = 0.0004 + sigma * 0.35 + rain_now * 0.002
		env.volumetric_fog_albedo = Color(fc.r, fc.g, fc.b)

	var fog_on: bool = float(wx.fog_base) > 0.0 or sigma > 0.0
	fog_quad.visible = fog_on
	if fog_on:
		fog_t += dt
		if fog_t > 1.0:
			fog_t = 0.0
			var f: PackedFloat32Array = world.lw.fog_field(cp.x, cp.z, FOG_SIZE, FOG_N)
			fog_img.set_data(FOG_N, FOG_N, false, Image.FORMAT_RF, f.to_byte_array());fog_tex.update(fog_img)
			fog_mat.set_shader_parameter("field_center", Vector2(cp.x, cp.z));fog_mat.set_shader_parameter("field_size", FOG_SIZE)
		fog_mat.set_shader_parameter("strength", 1.0 if not env.volumetric_fog_enabled else 0.8)
		fog_mat.set_shader_parameter("fog_color", Vector3(fc.r, fc.g, fc.b) * daylight * (1.0 + 0.4 * flash))
	else: fog_t = 1000000000.0

	var raining: bool = rain_now > 0.02
	rain.emitting = raining
	if raining:
		var wkn: float = float(wx.get("wind_here", wx.tws))
		var blow: = Vector3( - sin(twd), 0, cos(twd)) * wkn * 0.8
		var vel: = cam.global_transform.basis.z * -1.0
		rain.global_position = cp + Vector3(0, 11.0, 0) - blow * 0.5 + Vector3(vel.x, 0, vel.z) * 6.0
		var pm: ParticleProcessMaterial = rain.process_material
		pm.gravity = Vector3(blow.x * 2.0, -6.0, blow.z * 2.0);pm.direction = (Vector3(0, -19, 0) + blow).normalized()
		rain.amount_ratio = clamp(0.25 + rain_now, 0.0, 1.0)
		var rl: float = 0.25 + 0.75 * daylight
		rain_mat.albedo_color = Color(0.8 * rl + flash, 0.85 * rl + flash, 0.92 * rl + flash, 0.22)
