extends Node3D




var world: Node3D
var lw: Object
var building_mat: ShaderMaterial
var road_mat: ShaderMaterial
var rock_mat: ShaderMaterial
var deck_mat: ShaderMaterial
var landmark_mat: ShaderMaterial
var lantern_mat: ShaderMaterial
var berths: Array = []
var lights: Array = []
var building_count: = 0
var lantern_vis: = 0.0
var groups: = {}
var draw_distance: = 1.0
var built_quality: = -1
var stats: = {}
const MAX_LAMPS: = 8

func setup(w: Node3D) -> void :
	world = w;lw = w.lw
	building_mat = ShaderMaterial.new();building_mat.shader = load("res://shaders/world_building.gdshader");building_mat.set_shader_parameter("detail", w.detail_tex)
	var solid: Shader = load("res://shaders/world_solid.gdshader")
	road_mat = _solid(solid, 0.0, 0.92, 0.0, 0.0)
	rock_mat = _solid(solid, 1.0, 0.92, 0.0, 1.0)
	deck_mat = _solid(solid, 0.0, 0.85, 0.0, 1.0)
	landmark_mat = _solid(solid, 0.0, 0.7, 1.0, 1.0)
	lantern_mat = ShaderMaterial.new();lantern_mat.shader = load("res://shaders/world_lantern.gdshader");lantern_mat.render_priority = 6
	_build_harbours()
	_build_landmarks()

func _solid(sh: Shader, rocky: float, rough: float, smooth_n: float, wet: float) -> ShaderMaterial:
	var m: = ShaderMaterial.new();m.shader = sh
	m.set_shader_parameter("detail", world.detail_tex);m.set_shader_parameter("detail_n", world.detail_n_tex)
	m.set_shader_parameter("rocky", rocky);m.set_shader_parameter("roughness", rough);m.set_shader_parameter("smooth_normals", smooth_n);m.set_shader_parameter("wetline", wet)
	return m

func _tiles(group: String, tiles: Array, mat: Material, range_m: float, shadows: bool) -> int:
	if groups.has(group): groups[group].queue_free()
	var root: = Node3D.new();root.name = group;add_child(root);groups[group] = root
	var tris: = 0
	for d in tiles:
		var arr: = [];arr.resize(Mesh.ARRAY_MAX)
		arr[Mesh.ARRAY_VERTEX] = d.v;arr[Mesh.ARRAY_NORMAL] = d.n;arr[Mesh.ARRAY_COLOR] = d.c;arr[Mesh.ARRAY_INDEX] = d.i
		var m: = ArrayMesh.new();m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
		var mi: = MeshInstance3D.new();mi.mesh = m;mi.material_override = mat
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if shadows else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		if range_m > 0.0: mi.visibility_range_end = range_m * draw_distance;mi.visibility_range_end_margin = 50.0
		root.add_child(mi);tris += d.i.size() / 3
	return tris

func apply_quality(q: Dictionary) -> void :
	draw_distance = q.get("draw_distance", 1.0)
	var bq: int = q.get("buildings", 1)
	if bq != built_quality:
		built_quality = bq
		_build_scenery(bq)

func _build_scenery(q: int) -> void :
	var sc: Dictionary = lw.scenery(q, 480.0)
	if sc.is_empty(): return
	stats["scenery"] = sc.stats
	building_count = int(sc.stats.drawn)
	stats["building_tris"] = _tiles("buildings", sc.buildings, building_mat, 9000.0, true)
	stats["road_tris"] = _tiles("roads", sc.roads, road_mat, 5000.0, false)

func _build_harbours() -> void :
	var hb: Dictionary = lw.harbours(14000.0, 450)
	if hb.is_empty(): return
	berths = hb.berths
	stats["harbour_features"] = hb.features
	stats["rock_tris"] = _tiles("breakwaters", hb.rock, rock_mat, 16000.0, true)
	stats["deck_tris"] = _tiles("piers", hb.deck, deck_mat, 9000.0, true)

	var k: = 0
	for l in hb.lights:
		var p: Vector3 = l.pos
		_add_light({"pos": p + Vector3(0, 5.2, 0), "period": 4.0 + (k % 3), "color": Color(1.0, 0.16, 0.1) if k % 2 == 0 else Color(0.15, 1.0, 0.35), "phase": k * 1.7, "kind": "beacon", "height": 5.0})
		var post: = MeshInstance3D.new(); var cm: = CylinderMesh.new();cm.top_radius = 0.22;cm.bottom_radius = 0.38;cm.height = 5.0;cm.radial_segments = 10
		var sm: = StandardMaterial3D.new();sm.albedo_color = Color(0.85, 0.85, 0.82) if k % 2 == 0 else Color(0.15, 0.4, 0.2);sm.roughness = 0.6
		cm.material = sm;post.mesh = cm;post.position = p + Vector3(0, 2.5, 0);post.visibility_range_end = 3000.0;add_child(post)
		k += 1

func _build_landmarks() -> void :
	var lm: Dictionary = lw.landmarks(70000.0)
	if lm.is_empty(): return
	stats["landmark_tris"] = _tiles("landmarks", lm.mesh, landmark_mat, 0.0, true)
	stats["skyline_tris"] = _tiles("skyline", lm.skyline, building_mat, 0.0, false)
	for l in lm.lights: _add_light(l)

func _add_light(l: Dictionary) -> void :
	var quad: = MeshInstance3D.new(); var qm: = QuadMesh.new();qm.size = Vector2(2, 2);quad.mesh = qm
	quad.material_override = lantern_mat;quad.position = l.pos
	quad.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF;quad.extra_cull_margin = 400.0
	var col: Color = l.color
	var kind: String = l.get("kind", "lighthouse")
	quad.set_instance_shader_parameter("tint", col);quad.set_instance_shader_parameter("period", float(l.period));quad.set_instance_shader_parameter("phase", float(l.phase))
	quad.set_instance_shader_parameter("strength", 1.0 if kind == "lighthouse" else 0.45)
	add_child(quad)
	var e: = l.duplicate();e["node"] = quad;e["lamp"] = null
	lights.append(e)

func update(cam: Vector3, _dt: float, wx: Dictionary) -> void :
	var t: float = wx.get("time", 0.0)
	var night: float = world.sky.night_amount

	var murk: float = max(1.0 - smoothstep(800.0, 4000.0, float(wx.get("visibility", 1000000000.0))), float(wx.get("gloom", 0.0)) * 0.7)
	var vis: float = clamp(max(night, murk * 0.8), 0.0, 1.0)
	lantern_vis = vis
	lantern_mat.set_shader_parameter("sim_time", t);lantern_mat.set_shader_parameter("visible", vis)
	building_mat.set_shader_parameter("night", night)
	if world.terrain: world.terrain.house_mat.set_shader_parameter("night", night)

	if lights.is_empty(): return
	var order: Array = []
	for i in lights.size():
		var d: float = (lights[i].pos as Vector3).distance_to(cam)
		if d < 2500.0: order.append([d, i])
	order.sort_custom( func(a, b): return a[0] < b[0])
	var keep: = {}
	for k in min(order.size(), MAX_LAMPS): keep[order[k][1]] = true
	for i in lights.size():
		var l: Dictionary = lights[i]
		if vis > 0.02 and keep.has(i):
			if l.lamp == null:
				var lamp: = OmniLight3D.new();lamp.position = l.pos;lamp.light_color = l.color
				var big: bool = l.get("kind", "") == "lighthouse"
				lamp.omni_range = 420.0 if big else 90.0;lamp.omni_attenuation = 1.3;lamp.shadow_enabled = false
				lamp.light_specular = 1.0;add_child(lamp);l.lamp = lamp
			var on: = 1.0
			var period: float = l.period
			if period > 0.01:
				var ph: float = fmod((t + float(l.phase)) / period, 1.0)
				on = smoothstep(0.0, 0.04, ph) * (1.0 - smoothstep(0.16, 0.24, ph)) + 0.04
			l.lamp.light_energy = on * vis * (14.0 if l.get("kind", "") == "lighthouse" else 3.0)
			l.lamp.visible = true
		elif l.lamp != null:
			l.lamp.visible = false
