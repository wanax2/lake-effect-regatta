extends Node3D



const LEVELS: = [{"size": 960.0, "r": 2}, {"size": 3840.0, "r": 2}, {"size": 15360.0, "r": 3}]
const PROP_ROCK: = 4
const PROP_REED: = 5
const PROP_DOCK: = 6
const PROP_HOUSE: = 7

var world: Node3D
var lw: Object
var chunks: = {}
var by_id: = {}
var next_id: = 1
var mats: Array = []
var prop_mesh: Array = []
var card_mesh: ArrayMesh
var tree_mat: ShaderMaterial
var card_mat: ShaderMaterial
var rock_mat: ShaderMaterial
var dock_mat: ShaderMaterial
var house_mat: ShaderMaterial
var centre: = [Vector2i(1 << 30, 0), Vector2i(1 << 30, 0), Vector2i(1 << 30, 0)]
var radius: = [2, 2, 3]
var density: = 0.8
var near_range: = 240.0
var cells_n: = 96
var tree_count: = 0
var wanted_dirty: = true
var last_pos: = Vector3.ZERO

func setup(w: Node3D) -> void :
	world = w;lw = w.lw
	var sh: Shader = load("res://shaders/terrain.gdshader")
	for l in 3:
		var m: = ShaderMaterial.new();m.shader = sh
		m.set_shader_parameter("detail", w.detail_tex);m.set_shader_parameter("detail_n", w.detail_n_tex);m.set_shader_parameter("canopy", 0.0 if l == 0 else 1.0)
		mats.append(m)
	for k in 8: prop_mesh.append(_mesh(lw.prop_mesh(k)))
	var arr: = [];arr.resize(Mesh.ARRAY_MAX)
	arr[Mesh.ARRAY_VERTEX] = PackedVector3Array([Vector3(-0.5, 0, 0), Vector3(0.5, 0, 0), Vector3(0.5, 1, 0), Vector3(-0.5, 1, 0)])
	arr[Mesh.ARRAY_NORMAL] = PackedVector3Array([Vector3.UP, Vector3.UP, Vector3.UP, Vector3.UP])
	arr[Mesh.ARRAY_INDEX] = PackedInt32Array([0, 1, 2, 0, 2, 3])
	card_mesh = ArrayMesh.new();card_mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	card_mesh.custom_aabb = AABB(Vector3(-8, -1, -8), Vector3(16, 23, 16))
	tree_mat = ShaderMaterial.new();tree_mat.shader = load("res://shaders/world_tree.gdshader");tree_mat.set_shader_parameter("detail", w.detail_tex)
	card_mat = ShaderMaterial.new();card_mat.shader = load("res://shaders/world_impostor.gdshader");card_mat.set_shader_parameter("detail", w.detail_tex)
	var solid: Shader = load("res://shaders/world_solid.gdshader")
	rock_mat = ShaderMaterial.new();rock_mat.shader = solid;rock_mat.set_shader_parameter("detail", w.detail_tex);rock_mat.set_shader_parameter("detail_n", w.detail_n_tex)
	rock_mat.set_shader_parameter("smooth_normals", 0.7);rock_mat.set_shader_parameter("roughness", 0.9)
	dock_mat = ShaderMaterial.new();dock_mat.shader = solid;dock_mat.set_shader_parameter("detail", w.detail_tex);dock_mat.set_shader_parameter("detail_n", w.detail_n_tex)
	dock_mat.set_shader_parameter("roughness", 0.8)
	house_mat = ShaderMaterial.new();house_mat.shader = load("res://shaders/world_building.gdshader");house_mat.set_shader_parameter("detail", w.detail_tex)

func _mesh(d: Dictionary) -> ArrayMesh:
	var arr: = [];arr.resize(Mesh.ARRAY_MAX)
	arr[Mesh.ARRAY_VERTEX] = d.v;arr[Mesh.ARRAY_NORMAL] = d.n;arr[Mesh.ARRAY_COLOR] = d.c;arr[Mesh.ARRAY_INDEX] = d.i
	var m: = ArrayMesh.new();m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr);return m

func apply_quality(q: Dictionary) -> void :
	var dd: float = q.get("draw_distance", 1.0)
	var new_density: float = q.get("tree_density", 0.8)
	var new_n: int = q.get("terrain_n", 96)
	var new_r: = [2 if dd < 1.2 else 3, 2 if dd < 1.4 else 3, 2 if dd < 0.8 else (3 if dd < 1.4 else 4)]
	near_range = q.get("tree_near", 240.0)
	tree_mat.set_shader_parameter("leaf_cut", 0.0 if int(q.get("buildings", 1)) == 0 else 1.0)
	# A change of tier (auto-quality steps mid-race) must not blank the world: a new draw distance only adds or drops
	# the outer rings, and new tree density / mesh detail rebuilds the near ring in place, each old chunk staying on
	# screen until its replacement is ready.
	if new_r != radius:
		radius = new_r;wanted_dirty = true
	if new_density != density or new_n != cells_n:
		density = new_density;cells_n = new_n
		_rebuild_near()
	else:
		for c in chunks.values():
			if c.node != null and int(c.level) == 0: _set_ranges(c.node)

func flush() -> void :
	var ids: = PackedInt32Array()
	for c in chunks.values():
		ids.append(int(c.id))
		if c.node != null: c.node.queue_free()
		if c.has("old") and is_instance_valid(c.old): c.old.queue_free()
	lw.cancel(ids);chunks.clear();by_id.clear();tree_count = 0
	for l in 3: centre[l] = Vector2i(1 << 30, 0)
	for l in 3: mats[l].set_shader_parameter("hole", Vector4(0, 0, 0, 0))
	wanted_dirty = true

func _rebuild_near() -> void :
	var ids: = PackedInt32Array()
	for k in chunks:
		var ch: Dictionary = chunks[k]
		if int(ch.level) != 0: continue
		if ch.node == null: ids.append(int(ch.id))
		elif not ch.has("old"): ch["old"] = ch.node;ch["old_trees"] = int(ch.get("trees", 0))
		elif ch.node != ch.old: ch.node.queue_free()   # a replacement already arrived but is itself out of date
		by_id.erase(int(ch.id))
		var id: = next_id;next_id += 1
		ch.id = id;ch.node = null;by_id[id] = k
		lw.request_chunk(id, int(ch.i) * LEVELS[0].size, int(ch.j) * LEVELS[0].size, LEVELS[0].size, cells_n, 0, density, true)
	if ids.size() > 0: lw.cancel(ids)

func _drop_old(ch: Dictionary) -> void :
	if ch.has("old"):
		if is_instance_valid(ch.old): ch.old.queue_free()
		tree_count -= int(ch.old_trees);ch.erase("old");ch.erase("old_trees")

func _key(l: int, i: int, j: int) -> String: return "%d:%d:%d" % [l, i, j]


func want(pos: Vector3) -> void :
	last_pos = pos
	var req: Array = []
	for l in 3:
		var size: float = LEVELS[l].size
		var c: = Vector2i(int(floor(pos.x / size)), int(floor(pos.z / size)))
		if c == centre[l] and not wanted_dirty: continue
		centre[l] = c
		var r: int = radius[l]
		for j in range(c.y - r, c.y + r + 1):
			for i in range(c.x - r, c.x + r + 1):
				var k: = _key(l, i, j)
				if not chunks.has(k): req.append([l * 1000 + (i - c.x) * (i - c.x) + (j - c.y) * (j - c.y), l, i, j])
		var drop: Array = []
		for k in chunks:
			var ch: Dictionary = chunks[k]
			if int(ch.level) == l and (abs(int(ch.i) - c.x) > r + 1 or abs(int(ch.j) - c.y) > r + 1): drop.append(k)
		var ids: = PackedInt32Array()
		for k in drop:
			var ch: Dictionary = chunks[k]
			_drop_old(ch)
			if ch.node != null:
				tree_count -= int(ch.get("trees", 0));ch.node.queue_free()
			else: ids.append(int(ch.id))
			by_id.erase(int(ch.id));chunks.erase(k)
		if ids.size() > 0: lw.cancel(ids)
	wanted_dirty = false
	req.sort_custom( func(a, b): return a[0] < b[0])
	for q in req:
		var l: int = q[1]; var size: float = LEVELS[l].size
		var id: = next_id;next_id += 1
		chunks[_key(l, q[2], q[3])] = {"id": id, "level": l, "i": q[2], "j": q[3], "node": null}
		by_id[id] = _key(l, q[2], q[3])
		lw.request_chunk(id, q[2] * size, q[3] * size, size, cells_n if l == 0 else 64, l, density, true)

func count_trees() -> int:   # recount from the chunks on screen (tree_count is kept incrementally)
	var n: = 0
	for c in chunks.values():
		if c.node != null: n += int(c.get("trees", 0))
		elif c.has("old"): n += int(c.old_trees)
	return n

func near_complete() -> bool:
	for c in chunks.values():
		if c.node == null: return false
	return chunks.size() > 0

func update(pos: Vector3, _dt: float, wx: Dictionary) -> void :
	want(pos)
	var t: float = wx.get("time", 0.0)
	var twd: = deg_to_rad(float(wx.get("wind_from_here", wx.get("twd", 200.0))))
	var to: = Vector2( - sin(twd), cos(twd))
	var kn: float = float(wx.get("wind_here", 5.0)) / 0.5144
	tree_mat.set_shader_parameter("sim_time", fmod(t, 3600.0));tree_mat.set_shader_parameter("wind_dir", to);tree_mat.set_shader_parameter("wind", clamp(kn / 16.0, 0.05, 1.6))
	var sun: Vector3 = world.sky.light_dir
	for m in mats:
		m.set_shader_parameter("sim_time", fmod(t, 3600.0));m.set_shader_parameter("sun_dir", sun);m.set_shader_parameter("wetness", clamp(float(wx.get("rain", 0.0)) * 1.5, 0.0, 1.0))

func _mmi(buf: PackedFloat32Array, mesh: Mesh, mat: Material, shadows: bool) -> MultiMeshInstance3D:
	var mm: = MultiMesh.new();mm.transform_format = MultiMesh.TRANSFORM_3D;mm.use_colors = true;mm.mesh = mesh
	mm.instance_count = buf.size() / 16;mm.buffer = buf
	var n: = MultiMeshInstance3D.new();n.multimesh = mm;n.material_override = mat
	n.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if shadows else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	return n

func _set_ranges(root: Node3D) -> void :
	for n in root.get_children():
		if n.has_meta("near"):
			n.visibility_range_end = near_range;n.visibility_range_end_margin = 12.0
		elif n.has_meta("card"):
			n.visibility_range_begin = near_range;n.visibility_range_begin_margin = 12.0

func chunk_result(r: Dictionary) -> void :
	var id: = int(r.id)
	if not by_id.has(id): return
	var ch: Dictionary = chunks[by_id[id]]
	var l: = int(r.level); var size: float = r.size
	var root: = Node3D.new();root.position = Vector3(r.x0, 0, r.z0)
	var arr: = [];arr.resize(Mesh.ARRAY_MAX)
	arr[Mesh.ARRAY_VERTEX] = r.v;arr[Mesh.ARRAY_NORMAL] = r.nrm;arr[Mesh.ARRAY_COLOR] = r.c;arr[Mesh.ARRAY_TEX_UV] = r.uv;arr[Mesh.ARRAY_INDEX] = r.i
	var m: = ArrayMesh.new();m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	m.custom_aabb = AABB(Vector3(0, r.ymin, 0), Vector3(size, float(r.ymax) - float(r.ymin), size))
	var mi: = MeshInstance3D.new();mi.mesh = m;mi.material_override = mats[l]
	mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if l == 0 else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(mi)
	if l == 0:
		var cell: = size / 4.0
		for t in 4:
			for c in 16:
				var buf: PackedFloat32Array = r.near[t][c]
				if buf.size() == 0: continue
				var n: = _mmi(buf, prop_mesh[t], tree_mat, true);n.set_meta("near", true);root.add_child(n)
		for c in 16:
			var buf: PackedFloat32Array = r.far[c]
			if buf.size() == 0: continue
			var n: = _mmi(buf, card_mesh, card_mat, false);n.set_meta("card", true);n.extra_cull_margin = 26.0

			n.custom_aabb = AABB(Vector3((c % 4) * cell, float(r.ymin), (c / 4) * cell), Vector3(cell, float(r.ymax) - float(r.ymin) + 30.0, cell))
			root.add_child(n)
		for n in root.get_children():
			if n.has_meta("near"):
				var b: AABB = n.get_aabb()
				n.custom_aabb = b
		_set_ranges(root)
		if r.rocks.size() > 0:
			var n: = _mmi(r.rocks, prop_mesh[PROP_ROCK], rock_mat, false);n.visibility_range_end = 1400.0;root.add_child(n)
		if r.reeds.size() > 0:
			var n: = _mmi(r.reeds, prop_mesh[PROP_REED], tree_mat, false);n.visibility_range_end = 700.0;root.add_child(n)
		if r.docks.size() > 0:
			var n: = _mmi(r.docks, prop_mesh[PROP_DOCK], dock_mat, true);n.visibility_range_end = 2500.0;n.set_meta("docks", true);root.add_child(n)
		if r.houses.size() > 0:
			var n: = _mmi(r.houses, prop_mesh[PROP_HOUSE], house_mat, true);n.visibility_range_end = 5000.0;root.add_child(n)
		ch["trees"] = int(r.trees);tree_count += int(r.trees)
	add_child(root)
	_drop_old(ch)
	ch.node = root
	_update_holes()


func _update_holes() -> void :
	for l in 2:
		var c: Vector2i = centre[l]; var r: int = radius[l]; var size: float = LEVELS[l].size
		var all: = true
		for j in range(c.y - r, c.y + r + 1):
			for i in range(c.x - r, c.x + r + 1):
				var k: = _key(l, i, j)
				if not chunks.has(k) or chunks[k].node == null: all = false;break
			if not all: break
		if all:
			var inset: = 0.5
			mats[l + 1].set_shader_parameter("hole", Vector4((c.x - r) * size + inset, (c.y - r) * size + inset, (c.x + r + 1) * size - inset, (c.y + r + 1) * size - inset))

func dock_transforms() -> Array:
	var out: Array = []
	for c in chunks.values():
		if c.node == null: continue
		for n in c.node.get_children():
			if n.has_meta("docks"):
				var mm: MultiMesh = n.multimesh
				for k in mm.instance_count: out.append(c.node.transform * mm.get_instance_transform(k))
	return out
