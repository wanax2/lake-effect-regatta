extends Node3D



var world: Node3D
var lw: Object
var sim: Object
var mesh_node: MeshInstance3D
var mat: ShaderMaterial
var foam_tex: NoiseTexture2D
var gust_img: Image
var gust_tex: ImageTexture
var gust_t: = 1000000000.0
var bed_img: Image
var bed_tex: ImageTexture
var bed_at: = Vector2(1000000000000.0, 1000000000000.0)
var bed_pending: = false
var rings: = 0
var riders: Array = []   # other materials that ride the waves (the wakes): get the same wave uniforms
const GUST_N: = 64
const GUST_ROWS: = 2   # rows of the gust map per frame: a fresh map every 32 frames (half a second)
var gust_row: = -1
var gust_at: = Vector2.ZERO
var gust_buf: = PackedFloat32Array()
const GUST_SIZE: = 3200.0
const BED_N: = 160
const BED_SIZE: = 4800.0

func setup(w: Node3D) -> void :
	world = w;lw = w.lw;sim = w.sim
	mat = ShaderMaterial.new();mat.shader = load("res://shaders/water.gdshader")
	foam_tex = w.noise_tex(256, 0.03, false, 3, 4)
	mat.set_shader_parameter("ripple_a", w.noise_tex(256, 0.035, true, 11, 4))
	mat.set_shader_parameter("ripple_b", w.noise_tex(256, 0.02, true, 23, 5))
	mat.set_shader_parameter("foam_noise", foam_tex)
	gust_img = Image.create(GUST_N, GUST_N, false, Image.FORMAT_RF);gust_img.fill(Color(1, 0, 0))
	gust_tex = ImageTexture.create_from_image(gust_img)
	mat.set_shader_parameter("gust_tex", gust_tex)
	bed_img = Image.create(BED_N, BED_N, false, Image.FORMAT_RF);bed_img.fill(Color(-40, 0, 0))
	bed_tex = ImageTexture.create_from_image(bed_img)
	mat.set_shader_parameter("bed_tex", bed_tex)
	mesh_node = MeshInstance3D.new();mesh_node.material_override = mat
	mesh_node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF;add_child(mesh_node)
	var lake: String = w.venue.get("lake", "")

	if bool(w.venue.get("world_region", false)):
		mat.set_shader_parameter("deep_color", Color(0.012, 0.075, 0.135));mat.set_shader_parameter("shallow_color", Color(0.045, 0.21, 0.22))
		mat.set_shader_parameter("sss_color", Color(0.05, 0.36, 0.34));mat.set_shader_parameter("absorb", Vector3(0.45, 0.16, 0.12))
	elif lake.contains("Ontario") or lake.contains("Erie") or lake.contains("Huron") or lake.contains("Michigan") or lake.contains("Superior"):
		mat.set_shader_parameter("deep_color", Color(0.016, 0.092, 0.125));mat.set_shader_parameter("shallow_color", Color(0.05, 0.19, 0.17))
		mat.set_shader_parameter("absorb", Vector3(0.52, 0.22, 0.24))

func apply_quality(q: Dictionary) -> void :
	mat.set_shader_parameter("ssr_steps", int(q.get("ssr", 14)))
	var n: int = q.get("water_rings", 200)
	if n != rings:
		rings = n;_build_mesh(n)


func _build_mesh(seg: int) -> void :
	var grow: = 1.0 + 9.4 / seg
	var radii: = PackedFloat32Array([0.0]); var r: = 0.35
	while r < 60000.0:
		radii.push_back(r);r *= grow
	var v: = PackedVector3Array(); var idx: = PackedInt32Array()
	v.push_back(Vector3.ZERO)
	for i in range(1, radii.size()):
		for s in seg:
			var a: = TAU * (s + 0.5 * (i & 1)) / seg
			v.push_back(Vector3(cos(a) * radii[i], 0, sin(a) * radii[i]))
	for s in seg: idx.append_array([0, 1 + s, 1 + (s + 1) % seg])
	for i in range(1, radii.size() - 1):
		var b0: = 1 + (i - 1) * seg; var b1: = b0 + seg
		for s in seg:
			var s1: = (s + 1) % seg
			idx.append_array([b0 + s, b1 + s, b0 + s1, b0 + s1, b1 + s, b1 + s1])
	var arr: = [];arr.resize(Mesh.ARRAY_MAX);arr[Mesh.ARRAY_VERTEX] = v;arr[Mesh.ARRAY_INDEX] = idx
	var m: = ArrayMesh.new();m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	m.custom_aabb = AABB(Vector3(-70000, -20, -70000), Vector3(140000, 40, 140000))
	mesh_node.mesh = m

func depth_result(r: Dictionary) -> void :
	bed_pending = false
	var g: PackedFloat32Array = r.grid
	if g.size() != BED_N * BED_N: return
	bed_img.set_data(BED_N, BED_N, false, Image.FORMAT_RF, g.to_byte_array());bed_tex.update(bed_img)
	mat.set_shader_parameter("bed_center", Vector2(r.x0, r.z0));mat.set_shader_parameter("bed_size", BED_SIZE)

func update(cam: Vector3, dt: float, wx: Dictionary) -> void :
	var w: Dictionary = sim.waves(cam)
	var n: int = min(int(w.n), 14)
	var dir: PackedVector2Array = w.dir; var k: PackedFloat32Array = w.k; var a: PackedFloat32Array = w.a; var ph: PackedFloat32Array = w.ph; var om: PackedFloat32Array = w.w
	dir.resize(14);k.resize(14);a.resize(14);ph.resize(14);om.resize(14)
	mat.set_shader_parameter("w_n", n);mat.set_shader_parameter("w_dir", dir);mat.set_shader_parameter("w_k", k)
	mat.set_shader_parameter("w_a", a);mat.set_shader_parameter("w_ph", ph);mat.set_shader_parameter("w_w", om)
	mat.set_shader_parameter("cam_xz", Vector2(cam.x, cam.z))
	for r in riders:
		if r != null:
			r.set_shader_parameter("w_n", n);r.set_shader_parameter("w_dir", dir);r.set_shader_parameter("w_k", k)
			r.set_shader_parameter("w_a", a);r.set_shader_parameter("w_ph", ph);r.set_shader_parameter("cam_xz", Vector2(cam.x, cam.z))
	var t: float = wx.get("time", 0.0)
	mat.set_shader_parameter("sim_time", fmod(t, 3600.0))
	var twd: = deg_to_rad(float(wx.get("twd", 200.0)))
	mat.set_shader_parameter("wind_dir", Vector2( - sin(twd), cos(twd)))
	mat.set_shader_parameter("wind_kn", float(wx.get("tws", 5.0)) / 0.5144)
	mat.set_shader_parameter("rain", float(wx.get("rain", 0.0)))
	mat.set_shader_parameter("sun_dir", world.sky.light_dir)
	mat.set_shader_parameter("sun_color", world.sky.light_color)
	mat.set_shader_parameter("ambient", world.sky.day_amount)
	mesh_node.global_position = Vector3(cam.x, 0, cam.z)

	# the gust map is built a few rows per frame (a whole grid at once was a 5-20 ms hitch three times a second)
	if gust_row < 0:
		gust_row = 0;gust_at = Vector2(cam.x, cam.z);gust_buf = PackedFloat32Array()
	var rows: int = mini(GUST_ROWS, GUST_N - gust_row)
	if sim.has_method("gust_rows"):
		gust_buf.append_array(sim.gust_rows(gust_at.x, gust_at.y, GUST_SIZE, GUST_N, gust_row, rows));gust_row += rows
	else:
		gust_buf = sim.gust_grid(gust_at.x, gust_at.y, GUST_SIZE, GUST_N);gust_row = GUST_N
	if gust_row >= GUST_N:
		if gust_buf.size() == GUST_N * GUST_N:
			gust_img.set_data(GUST_N, GUST_N, false, Image.FORMAT_RF, gust_buf.to_byte_array());gust_tex.update(gust_img)
			mat.set_shader_parameter("gust_center", gust_at);mat.set_shader_parameter("gust_size", GUST_SIZE)
		gust_row = -1

	if not bed_pending and Vector2(cam.x, cam.z).distance_to(bed_at) > 600.0:
		bed_at = Vector2(cam.x, cam.z);bed_pending = true
		lw.request_depth(0, cam.x, cam.z, BED_SIZE, BED_N)
