extends Node3D






const MOOR_FULL: = 240.0

var api: Object
var marks: Array = []
var _hull_shader: Shader
var _flag_mat: StandardMaterial3D
var _moor: = {}
var _frame: = 0

func setup(boats_api: Object, opts: Dictionary = {}) -> void :
	api = boats_api
	if api == null or not api.ready(): return
	_hull_shader = load("res://shaders/boat_hull.gdshader")
	var Fleet = load("res://boats/fleet.gd")
	var meshes: Dictionary = api.mark_meshes(); var built: = {}
	for k in meshes: built[k] = Fleet.mesh_from(meshes[k])
	_flag_mat = StandardMaterial3D.new();_flag_mat.vertex_color_use_as_albedo = true;_flag_mat.vertex_color_is_srgb = true
	_flag_mat.cull_mode = BaseMaterial3D.CULL_DISABLED;_flag_mat.roughness = 0.8;_flag_mat.backlight_enabled = true;_flag_mat.backlight = Color(0.35, 0.35, 0.35)
	for m in api.marks():
		var kind: String = m.kind; var boat: bool = kind == "committee" or kind == "finboat"
		var mi: = MeshInstance3D.new();mi.mesh = built["committee"] if boat else built.get(kind, built["buoy"])
		var mat: ShaderMaterial = Fleet.hull_material(_hull_shader, Color(0.82, 0.8, 0.74), true)
		if not boat and kind != "waypoint":
			mat.set_shader_parameter("tint", m.color);mat.set_shader_parameter("tint_strength", 1.0)
		mi.material_override = mat;mi.transform = m.xform;add_child(mi)
		var e: = {"node": mi, "kind": kind, "flags": null, "flag_mesh": null}
		if boat:
			var fm: = ArrayMesh.new();fm.custom_aabb = AABB(Vector3(-3, 4, -3), Vector3(6, 5, 6))
			var fl: = MeshInstance3D.new();fl.mesh = fm;fl.material_override = _flag_mat;mi.add_child(fl)
			e.flags = fl;e.flag_mesh = fm
		marks.append(e)
	if bool(opts.get("moored", true)): _build_moored(float(opts.get("moor_radius", 6000.0)), int(opts.get("moor_cap", 360)), opts.get("berths", []))



func _build_moored(radius: float, cap: int, berths: Array) -> void :
	var d: Dictionary = api.moored(radius, cap)
	if d.is_empty(): return
	var cls: PackedInt32Array = d.cls; var xforms: Array = d.xforms
	if berths.size() > 0:
		var half: = []
		for c in d.full.size():
			var h: = 0.0
			for v in d.full[c].v: h = maxf(h, absf(v.z))
			half.append(h)
		cls = PackedInt32Array();xforms = []
		var rs: = 12345
		for b in berths:
			if cls.size() >= cap: break
			rs = (rs * 1103515245 + 12345) & 2147483647
			var c: = (rs >> 8) % half.size(); var tries: = 0
			while half[c] * 2.0 > float(b.loa) + 1.5 and tries < half.size(): c = (c + 1) % half.size();tries += 1
			if tries >= half.size(): continue
			var p: Vector3 = b.pos
			cls.push_back(c);xforms.append(Transform3D(Basis(Vector3.UP, float(b.yaw)), Vector3(p.x, 0.0, p.z)))
	if cls.size() == 0 or OS.get_environment("LFX_DBG") == "nomoor": return
	var Fleet = load("res://boats/fleet.gd")
	var mat: ShaderMaterial = Fleet.hull_material(_hull_shader, Color(0.8, 0.8, 0.8), true)
	var full: = []; var lod: = []
	for c in d.full.size():
		for pass_ in 2:
			var mm: = MultiMesh.new();mm.transform_format = MultiMesh.TRANSFORM_3D;mm.mesh = Fleet.mesh_from(d.full[c] if pass_ == 0 else d.lod[c])
			var n: = 0
			for k in cls: if k == c: n += 1
			mm.instance_count = max(n, 1);mm.visible_instance_count = 0
			var mmi: = MultiMeshInstance3D.new();mmi.multimesh = mm;mmi.material_override = mat
			mmi.custom_aabb = AABB(Vector3(-100000.0, -20, -100000.0), Vector3(200000.0, 100, 200000.0))
			if pass_ == 1: mmi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			add_child(mmi);(full if pass_ == 0 else lod).append(mm)
	_moor = {"cls": cls, "xforms": xforms, "full": full, "lod": lod, "key": -1}

func moored_count() -> int:
	return _moor.cls.size() if not _moor.is_empty() else 0

func update(_dt: float, cam: Vector3) -> void :
	if api == null or not api.ready(): return
	_frame += 1
	var ms: Array = api.marks()
	for i in min(ms.size(), marks.size()):
		var e: Dictionary = marks[i]; var node: MeshInstance3D = e.node;node.transform = ms[i].xform
		if e.flags != null:
			var d: float = cam.distance_to(node.position)
			if d < 400.0 or _frame % 12 == i % 12 or e.flag_mesh.get_surface_count() == 0:
				var g: Dictionary = api.flags_mesh(e.kind == "finboat")
				var fm: ArrayMesh = e.flag_mesh;fm.clear_surfaces()
				if g.v.size() > 0:
					var arr: = [];arr.resize(Mesh.ARRAY_MAX)
					arr[Mesh.ARRAY_VERTEX] = g.v;arr[Mesh.ARRAY_NORMAL] = g.n;arr[Mesh.ARRAY_COLOR] = g.c;arr[Mesh.ARRAY_INDEX] = g.i
					fm.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	if not _moor.is_empty() and (_frame % 20 == 1): _sort_moored(cam)


func _sort_moored(cam: Vector3) -> void :
	var cls: PackedInt32Array = _moor.cls; var xs: Array = _moor.xforms
	var near: = PackedInt32Array(); var key: = 0
	for k in cls.size():
		var t: Transform3D = xs[k]
		if cam.distance_to(t.origin) < MOOR_FULL: near.push_back(k);key = (key * 31 + k + 1) & 2147483647
	if key == int(_moor.key) and int(_moor.key) != -1: return
	_moor.key = key
	var nf: = []; var nl: = []
	for c in _moor.full.size(): nf.append(0);nl.append(0)
	var is_near: = {}
	for k in near: is_near[k] = true
	for k in cls.size():
		var c: int = cls[k]
		if is_near.has(k):
			_moor.full[c].set_instance_transform(nf[c], xs[k]);nf[c] += 1
		else:
			_moor.lod[c].set_instance_transform(nl[c], xs[k]);nl[c] += 1
	for c in _moor.full.size():
		_moor.full[c].visible_instance_count = nf[c];_moor.lod[c].visible_instance_count = nl[c]
