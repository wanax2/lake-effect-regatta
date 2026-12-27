extends Node3D
const T: = preload("res://ui/theme.gd")








const NEAR_CREW: = 70.0
const MID_CREW: = 250.0
const HULL_LOD: = 420.0
const SAIL_NEAR: = 90.0

var api: Object
var livery: Dictionary = {}
var boats: Array = []
var helm_view: = false
var player: = 0
var shadows_far: = 160.0
var quality: = 2

var _hull_shader: Shader
var _sail_shader: Shader
var _crew_mat: StandardMaterial3D
var _far_crew: MultiMeshInstance3D
var _wake: MeshInstance3D
var _wake_mesh: ArrayMesh
var _wake_mat: ShaderMaterial
var _spray: GPUParticles3D
var _frame: = 0
var prof: = [0, 0, 0, 0, 0]
var _spray_on: = true

static func mesh_from(d: Dictionary, with_uv: = false) -> ArrayMesh:
	var m: = ArrayMesh.new()
	if d.is_empty() or d.v.size() == 0: return m
	var arr: = [];arr.resize(Mesh.ARRAY_MAX)
	arr[Mesh.ARRAY_VERTEX] = d.v;arr[Mesh.ARRAY_NORMAL] = d.n;arr[Mesh.ARRAY_COLOR] = d.c;arr[Mesh.ARRAY_INDEX] = d.i
	if with_uv and d.has("uv"): arr[Mesh.ARRAY_TEX_UV] = d.uv
	m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	return m

static func _refill(m: ArrayMesh, d: Dictionary, with_uv: bool) -> void :
	m.clear_surfaces()
	if d.is_empty() or d.v.size() == 0: return
	var arr: = [];arr.resize(Mesh.ARRAY_MAX)
	arr[Mesh.ARRAY_VERTEX] = d.v;arr[Mesh.ARRAY_NORMAL] = d.n;arr[Mesh.ARRAY_COLOR] = d.c;arr[Mesh.ARRAY_INDEX] = d.i
	if with_uv and d.has("uv"): arr[Mesh.ARRAY_TEX_UV] = d.uv
	m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)

static func hull_material(shader: Shader, nonskid: Color, antifoul: bool) -> ShaderMaterial:
	var m: = ShaderMaterial.new();m.shader = shader
	m.set_shader_parameter("nonskid_srgb", Vector3(nonskid.r, nonskid.g, nonskid.b))
	m.set_shader_parameter("antifoul", 1.0 if antifoul else 0.0)
	return m

func setup(opts: Dictionary = {}) -> bool:
	if not ClassDB.class_exists("LfxBoats"): return false
	api = ClassDB.instantiate("LfxBoats")
	if not api.ready(): return false
	quality = int(opts.get("quality", 2));_spray_on = bool(opts.get("spray", true))
	livery = opts.get("livery", {})
	if RenderingServer.get_current_rendering_method() == "gl_compatibility": _spray_on = false
	_hull_shader = load("res://shaders/boat_hull.gdshader");_sail_shader = load("res://shaders/boat_sail.gdshader")
	_crew_mat = StandardMaterial3D.new();_crew_mat.vertex_color_use_as_albedo = true;_crew_mat.vertex_color_is_srgb = true
	_crew_mat.roughness = 0.78;_crew_mat.cull_mode = BaseMaterial3D.CULL_DISABLED
	api.reset_meshes()
	for i in api.count(): _add_boat(i)
	if OS.get_environment("LFX_TEST_KITE") != "": api.set_kite(player, true, true)
	_build_far_crew()
	_build_wake(opts.get("foam_noise", null))
	var water = opts.get("water", null)
	if water != null:   # the wake shader rides the water's waves on the GPU (exactly on the drawn surface, and no per-vertex wave sums here)
		water.riders = [_wake_mat];api.set_gpu_waves(true)   # one fleet at a time
	if _spray_on: _build_spray()
	return true

func clear() -> void :
	for c in get_children(): c.queue_free()
	boats.clear();api = null

func _add_boat(i: int) -> void :
	var info: Dictionary = api.model_data(i)
	var root: = Node3D.new();root.name = "Boat%d" % i;add_child(root)
	var hmat: = hull_material(_hull_shader, info.nonskid, Color(info.bottom).v > 0.001 or not bool(info.dinghy))
	var top: float = float(info.mast_top) + 1.0; var loa: float = info.loa
	var box: = AABB(Vector3( - loa, -3.5, - loa), Vector3(2.0 * loa, top + 3.5, 2.0 * loa))
	# (the hull has a material of its own: it knows where the hull is, so the gunwale, the waterline and the owner's paint
	# can be drawn along it - the spars and rudders must not pick those up)
	var pmat: = hull_material(_hull_shader, info.nonskid, Color(info.bottom).v > 0.001 or not bool(info.dinghy))
	var fr: PackedFloat32Array = info.get("frame", PackedFloat32Array())
	if fr.size() == 9:
		var hc: Color = info.hull_color
		pmat.set_shader_parameter("hull_srgb", Vector3(hc.r, hc.g, hc.b));pmat.set_shader_parameter("frame", fr)
		if bool(info.player): _paint(pmat, hc)
	var hull: = MeshInstance3D.new();hull.mesh = mesh_from(info.hull);hull.material_override = pmat
	hull.visibility_range_end = HULL_LOD;hull.visibility_range_end_margin = 20.0;root.add_child(hull)
	var lod: = MeshInstance3D.new();lod.mesh = mesh_from(info.lod);lod.material_override = hmat
	lod.visibility_range_begin = HULL_LOD;lod.visibility_range_begin_margin = 20.0;lod.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF;root.add_child(lod)
	var boom: = MeshInstance3D.new();boom.mesh = mesh_from(info.boom);boom.material_override = hmat
	boom.visibility_range_end = HULL_LOD * 2.0;root.add_child(boom)
	var rudders: Array = []
	for r in info.rudders:
		var piv: = Node3D.new();piv.position = r.pivot;root.add_child(piv)
		var rm: = MeshInstance3D.new();rm.mesh = mesh_from(r);rm.material_override = hmat;rm.position = - Vector3(r.pivot)
		rm.visibility_range_end = HULL_LOD;piv.add_child(rm);rudders.append(piv)
	var sail_mesh: = ArrayMesh.new();sail_mesh.custom_aabb = box
	var sails: = MeshInstance3D.new();sails.mesh = sail_mesh
	var smat: = ShaderMaterial.new();smat.shader = _sail_shader
	smat.set_shader_parameter("cloth_type", {"dacron": 0, "laminate": 1, "dark": 2, "mylar": 3}.get(String(info.cloth), 0))
	smat.set_shader_parameter("has_window", bool(info.window))
	var st: PackedColorArray = info.sail_stripes
	if st.size() > 0:
		var cols: = PackedVector3Array()
		for k in 4: cols.push_back(Vector3(st[k % st.size()].r, st[k % st.size()].g, st[k % st.size()].b))
		smat.set_shader_parameter("stripe_n", min(st.size(), 4));smat.set_shader_parameter("stripe_col", cols)
		smat.set_shader_parameter("stripe_mode", 2 if String(info.rig) == "lateen" else (1 if bool(info.cat) else 0))
	sails.material_override = smat;root.add_child(sails)
	var crew_mesh: = ArrayMesh.new();crew_mesh.custom_aabb = box
	var crew: = MeshInstance3D.new();crew.mesh = crew_mesh;crew.material_override = _crew_mat;root.add_child(crew)
	info["mast_z"] = float(info.mast_z)
	boats.append({"root": root, "info": info, "hull": hull, "boom": boom, "rudders": rudders, "sails": sails, "sail_mesh": sail_mesh, 
		"crew": crew, "crew_mesh": crew_mesh, "sail_next": 0.0, "crew_next": 0.0, "sail_ok": false, "crew_ok": false, "side": 1.0, "dist": 0.0, "frame": {}, "crew_far": false, "player": bool(info.player)})
	if bool(info.player): player = i

func _paint(m: ShaderMaterial, hull: Color) -> void :
	var st: int = int(livery.get("stripe", 0))
	if st != 0: m.set_shader_parameter("stripe_col", Color(((st >> 16) & 255) / 255.0, ((st >> 8) & 255) / 255.0, (st & 255) / 255.0, 1.0))
	var nm: String = String(livery.get("name", "")).strip_edges()
	if nm == "": return
	m.set_shader_parameter("name_col", Color(0.96, 0.96, 0.93) if hull.get_luminance() < 0.42 else Color(0.05, 0.08, 0.18))
	_name_texture(nm, m)

# The name is drawn once, as white lettering on black, in a small off-screen picture; the hull shader lays it on the boat.
func _name_texture(text: String, m: ShaderMaterial) -> void :
	var ls: = LabelSettings.new();ls.font = T.bold if T.bold else ThemeDB.fallback_font;ls.font_size = 96;ls.font_color = Color.WHITE
	var sz: Vector2 = ls.font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, 96)
	var w: = int(ceil(sz.x)) + 32; var h: = int(ceil(sz.y)) + 12
	var vp: = SubViewport.new();vp.size = Vector2i(w, h);vp.disable_3d = true;vp.transparent_bg = false
	vp.render_target_update_mode = SubViewport.UPDATE_ALWAYS
	var bg: = ColorRect.new();bg.color = Color.BLACK;bg.size = Vector2(w, h);vp.add_child(bg)
	var lab: = Label.new();lab.text = text;lab.label_settings = ls;lab.position = Vector2(16, 6);vp.add_child(lab)
	add_child(vp)
	await RenderingServer.frame_post_draw
	await RenderingServer.frame_post_draw
	if not is_instance_valid(vp): return
	var img: Image = vp.get_texture().get_image()
	vp.queue_free()
	if img == null or img.is_empty(): return
	img.convert(Image.FORMAT_L8);img.generate_mipmaps()
	m.set_shader_parameter("name_tex", ImageTexture.create_from_image(img))
	m.set_shader_parameter("name_aspect", float(w) / float(h));m.set_shader_parameter("name_on", 1.0)

func _build_far_crew() -> void :
	var mm: = MultiMesh.new();mm.transform_format = MultiMesh.TRANSFORM_3D;mm.mesh = mesh_from(api.far_crew_mesh())
	var n: = 0
	for b in boats: n += int(b.info.crew)
	mm.instance_count = max(n, 1);mm.visible_instance_count = 0
	_far_crew = MultiMeshInstance3D.new();_far_crew.multimesh = mm;_far_crew.material_override = _crew_mat
	_far_crew.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_far_crew.custom_aabb = AABB(Vector3(-100000.0, -50, -100000.0), Vector3(200000.0, 200, 200000.0));add_child(_far_crew)

func _build_wake(noise) -> void :
	if noise == null:
		var n: = FastNoiseLite.new();n.noise_type = FastNoiseLite.TYPE_SIMPLEX_SMOOTH;n.frequency = 0.03;n.fractal_type = FastNoiseLite.FRACTAL_FBM;n.fractal_octaves = 4;n.seed = 9
		var t: = NoiseTexture2D.new();t.width = 256;t.height = 256;t.seamless = true;t.noise = n;t.generate_mipmaps = true;noise = t
	_wake_mat = ShaderMaterial.new();_wake_mat.shader = load("res://shaders/boat_wake.gdshader")
	_wake_mat.set_shader_parameter("foam_noise", noise);_wake_mat.render_priority = 1
	_wake_mesh = ArrayMesh.new();_wake_mesh.custom_aabb = AABB(Vector3(-100000.0, -50, -100000.0), Vector3(200000.0, 100, 200000.0))
	_wake = MeshInstance3D.new();_wake.mesh = _wake_mesh;_wake.material_override = _wake_mat
	_wake.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF;add_child(_wake)

func _build_spray() -> void :
	_spray = GPUParticles3D.new();_spray.amount = 3000;_spray.lifetime = 1.3;_spray.emitting = false;_spray.one_shot = false
	_spray.local_coords = false;_spray.explosiveness = 0.0;_spray.fixed_fps = 0;_spray.interpolate = false
	_spray.visibility_aabb = AABB(Vector3(-100000.0, -50, -100000.0), Vector3(200000.0, 200, 200000.0))
	var pm: = ParticleProcessMaterial.new();pm.gravity = Vector3(0, -9.81, 0);pm.damping_min = 1.0;pm.damping_max = 1.6
	pm.initial_velocity_min = 0.0;pm.initial_velocity_max = 0.0;pm.spread = 0.0;pm.scale_min = 0.5;pm.scale_max = 1.6
	var sc: = Curve.new();sc.max_value = 3.0;sc.add_point(Vector2(0, 0.7));sc.add_point(Vector2(1, 3.0))
	var sct: = CurveTexture.new();sct.curve = sc;pm.scale_curve = sct
	var gr: = Gradient.new();gr.set_color(0, Color(1, 1, 1, 0.7));gr.set_color(1, Color(1, 1, 1, 0.0))
	var grt: = GradientTexture1D.new();grt.gradient = gr;pm.color_ramp = grt
	_spray.process_material = pm
	var q: = QuadMesh.new();q.size = Vector2(0.15, 0.15)
	var dm: = StandardMaterial3D.new();dm.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES;dm.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	dm.vertex_color_use_as_albedo = true;dm.shading_mode = BaseMaterial3D.SHADING_MODE_PER_VERTEX;dm.roughness = 1.0;dm.specular_mode = BaseMaterial3D.SPECULAR_DISABLED
	dm.albedo_color = Color(0.96, 0.98, 1.0)
	var g2: = Gradient.new();g2.set_color(0, Color(1, 1, 1, 1));g2.set_color(1, Color(1, 1, 1, 0));g2.add_point(0.35, Color(1, 1, 1, 0.45))
	var gt: = GradientTexture2D.new();gt.gradient = g2;gt.fill = GradientTexture2D.FILL_RADIAL;gt.fill_from = Vector2(0.5, 0.5);gt.fill_to = Vector2(1.0, 0.5);gt.width = 64;gt.height = 64
	dm.albedo_texture = gt;dm.billboard_keep_scale = true;dm.render_priority = 2
	q.material = dm;_spray.draw_pass_1 = q;_spray.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(_spray)


func update(dt: float, cam: Vector3) -> void :
	if api == null or not api.ready(): return
	_frame += 1
	var qs: float = [0.5, 0.75, 1.0][clampi(quality, 0, 2)]
	var far_n: = 0; var mm: MultiMesh = _far_crew.multimesh
	for i in boats.size():
		var b: Dictionary = boats[i]; var f: Dictionary = api.frame(i);b.frame = f
		var root: Node3D = b.root;root.transform = f.xform
		var d: float = cam.distance_to(root.position);b.dist = d
		var boom: MeshInstance3D = b.boom;boom.transform = f.boom
		for piv in b.rudders: piv.rotation.y = float(f.rudder)
		var side: float = float(f.side) if float(f.side) != 0.0 else 1.0
		b.side = lerp(float(b.side), side, clamp(dt * 6.0, 0.0, 1.0)) if dt > 0.0 else side
		var mine: bool = i == player


		var now: = Time.get_ticks_msec() * 0.001
		var gap: = 0.0 if (mine or d < 25.0) else (0.033 if d < 220.0 * qs else (0.085 if d < 600.0 * qs else 0.25))
		if now >= float(b.sail_next) or not bool(b.sail_ok):
			var q0: = Time.get_ticks_usec()
			b.sail_ok = api.sails_into(i, b.sail_mesh);b.sail_next = now + gap * (0.85 + 0.3 * fposmod(i * 0.37, 1.0));prof[0] += Time.get_ticks_usec() - q0
		var sails: MeshInstance3D = b.sails
		sails.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_DOUBLE_SIDED if d < shadows_far else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF

		var crew: MeshInstance3D = b.crew
		if d < MID_CREW * qs:
			var near: bool = d < NEAR_CREW * qs
			var cgap: = 0.016 if (mine or d < 25.0) else (0.04 if near else 0.08)
			if now >= float(b.crew_next) or b.crew_far or not bool(b.crew_ok):
				var q2: = Time.get_ticks_usec()
				b.crew_ok = api.crew_into(i, helm_view and mine, 0 if near else 1, b.crew_mesh);b.crew_next = now + cgap;prof[2] += Time.get_ticks_usec() - q2
			crew.visible = true;b.crew_far = false
			crew.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if d < shadows_far * 0.6 else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		else:
			crew.visible = false;b.crew_far = true
			if d < 2500.0 and not bool(f.capsized):
				for p in api.far_crew(i):
					if far_n < mm.instance_count:
						mm.set_instance_transform(far_n, root.transform * Transform3D(Basis.IDENTITY, p));far_n += 1
	mm.visible_instance_count = far_n
	var q4: = Time.get_ticks_usec()
	_update_wake(dt, cam);prof[4] += Time.get_ticks_usec() - q4

func _update_wake(dt: float, cam: Vector3) -> void :
	var w: Dictionary = api.wake(cam, dt)
	_wake_mesh.clear_surfaces()
	var v: PackedVector3Array = w.v
	if v.size() > 0:
		var arr: = [];arr.resize(Mesh.ARRAY_MAX)
		arr[Mesh.ARRAY_VERTEX] = v;arr[Mesh.ARRAY_COLOR] = w.c;arr[Mesh.ARRAY_TEX_UV] = w.uv
		_wake_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	if _spray == null: return
	var sp: PackedVector3Array = w.sp_pos; var sv: PackedVector3Array = w.sp_vel; var ss: PackedFloat32Array = w.sp_size
	var flags: = GPUParticles3D.EMIT_FLAG_POSITION | GPUParticles3D.EMIT_FLAG_VELOCITY
	for k in sp.size():
		_spray.emit_particle(Transform3D(Basis.IDENTITY, sp[k]), sv[k], Color.WHITE, Color.WHITE, flags)


func boat_xform(i: int) -> Transform3D:
	return boats[i].root.transform if i >= 0 and i < boats.size() else Transform3D.IDENTITY
