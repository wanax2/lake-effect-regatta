extends Node3D




signal lightning(distance_m: float)

const World: = preload("res://world/world.gd")
const Fleet: = preload("res://boats/fleet.gd")
const RaceObjects: = preload("res://boats/race_objects.gd")
const TIER_NAMES: = ["low", "medium", "high", "ultra"]

var sim: Object
var prof: = {}
var peak: = {}   # worst frame (usec) per part
var game: Object
var world: Node3D
var fleet: Node3D
var ro: Node3D
var origin: = Vector2.ZERO
var helm_view: = false
var show_lay: = true
var race: = true
var tier: = -1
var gfx_key: = ""
var _ghost: Node3D
var _ghost_tried: = false
var _lay: MeshInstance3D
var _lay_mesh: ImmediateMesh
var _frame: = 0
# The stage: a bare scene for the tilted tactics view - the chart laid flat, one light, a plain sky. The boats and
# marks are the real ones. With `minimal` the world (terrain, water, sky, towns) is never built at all.
var minimal: = false
var stage: Node3D
var stage_on: = false
var _st_plane: MeshInstance3D
var _st_mat: ShaderMaterial
var _st_env: Environment
const STAGE_SEA: = Color(0.23, 0.50, 0.68)


func build(sim_: Object, game_: Object, opts: Dictionary = {}) -> bool:
	sim = sim_;game = game_;race = bool(opts.get("race", true))
	origin = sim.origin()
	var t0: = Time.get_ticks_msec(); var tl: = OS.get_environment("LFX_TIME") != ""
	var g: Dictionary = opts.get("gfx", {})
	minimal = bool(opts.get("minimal", false))
	if not minimal: world = World.new();world.name = "World";add_child(world)
	if world == null: pass
	elif not world.setup(sim, {"quality": world_quality(g)}):
		world.queue_free();world = null
	else:
		world.lightning.connect( func(d, _serial): lightning.emit(d))
		if String(opts.get("weather", "")) != "": world.weather_preset(String(opts.weather))
	if tl: print("TIME world.setup ", Time.get_ticks_msec() - t0);t0 = Time.get_ticks_msec()
	fleet = Fleet.new();fleet.name = "Fleet";add_child(fleet)
	if not fleet.setup({"quality": boat_lod(g), "foam_noise": world.water.foam_tex if world else null, "water": world.water if world else null, "livery": _livery()}):
		fleet.queue_free();fleet = null
	else:
		ro = RaceObjects.new();ro.name = "RaceObjects";add_child(ro)


		var berths: Array = []
		if world:
			for b in world.berths():
				if world.ground_height(b.pos) < -0.5: berths.append(b)
		ro.setup(fleet.api, {"berths": berths, "moored": not minimal and (world == null or berths.size() > 0)})
	if tl: print("TIME fleet+ro ", Time.get_ticks_msec() - t0);t0 = Time.get_ticks_msec()
	apply_settings(g)
	if tl: print("TIME settings ", Time.get_ticks_msec() - t0);t0 = Time.get_ticks_msec()
	var dbg: = OS.get_environment("LFX_DBG")
	if dbg != "" and world:
		for part in dbg.split(","):
			match part:
				"nofleet": if fleet: fleet.visible = false
				"noro": if ro: ro.visible = false
				"nobuilt": world.built.visible = false
				"noterrain": world.terrain.visible = false
				"nowater": world.water.visible = false
				"noglow": world.sky.env.glow_enabled = false
	if world and bool(opts.get("prime", false)): world.prime(Vector3.ZERO, int(opts.get("prime_ms", 20000)))
	if tl: print("TIME prime ", Time.get_ticks_msec() - t0)
	_build_stage()
	return (world != null or minimal) and fleet != null

func _build_stage() -> void :
	stage = Node3D.new();stage.name = "Stage";stage.visible = false;add_child(stage)
	var sea: = MeshInstance3D.new(); var sm: = PlaneMesh.new();sm.size = Vector2(160000, 160000);sea.mesh = sm;sea.position.y = -0.3
	var sea_mat: = StandardMaterial3D.new();sea_mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED;sea_mat.albedo_color = STAGE_SEA;sea.material_override = sea_mat;stage.add_child(sea)
	_st_plane = MeshInstance3D.new(); var pm: = PlaneMesh.new();pm.size = Vector2(1, 1);_st_plane.mesh = pm;_st_plane.visible = false
	_st_mat = ShaderMaterial.new();_st_mat.shader = load("res://shaders/stage_chart.gdshader");_st_plane.material_override = _st_mat;stage.add_child(_st_plane)
	var sun: = DirectionalLight3D.new();sun.rotation = Vector3(deg_to_rad(-58.0), deg_to_rad(35.0), 0.0);sun.light_energy = 1.25;sun.shadow_enabled = false;stage.add_child(sun)
	_st_env = Environment.new();_st_env.background_mode = Environment.BG_COLOR;_st_env.background_color = Color(0.62, 0.78, 0.88)
	_st_env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR;_st_env.ambient_light_color = Color(0.86, 0.9, 0.95);_st_env.ambient_light_energy = 0.75

# The stage on: the world (if there is one) is hidden and the camera gets the stage's plain sky
func set_stage(on: bool, cam: Camera3D) -> void :
	if stage == null or on == stage_on: return
	stage_on = on;stage.visible = on
	if world: world.visible = not on
	if _lay: _lay.visible = _lay.visible and not on
	if _ghost: _ghost.visible = _ghost.visible and not on
	cam.environment = _st_env if on else null

# the chart picture to lay on the stage: its centre in world metres and the metres it spans
func stage_chart(tex: Texture2D, centre: Vector2, span: float) -> void :
	if _st_plane == null or tex == null: return
	_st_plane.visible = true;_st_plane.position = Vector3(centre.x - origin.x, 0.0, centre.y - origin.y);_st_plane.scale = Vector3(span, 1.0, span)
	_st_mat.set_shader_parameter("chart", tex)



static func tier_of(g: Dictionary) -> int:
	var p: = int(g.get("preset", 2))
	if p > 3: p = 2 if int(g.get("shadows", 2)) >= 2 else 1
	return clampi(p - int(g.get("aq", 0)) / 2, 0, 3)

static func world_quality(g: Dictionary) -> Dictionary:
	var t: = tier_of(g); var q: Dictionary = World.TIERS[TIER_NAMES[t]].duplicate()
	var aq: = int(g.get("aq", 0))
	var sh: = int(g.get("shadows", 2))
	q["shadows"] = 0 if sh <= 0 else (1 if sh == 1 else maxi(2, int(q.shadows)))
	if aq >= 2: q["shadows"] = mini(int(q.shadows), 1)
	q["ssr"] = (maxi(14, int(q.ssr)) if aq < 3 else 10) if bool(g.get("ssr", true)) else 0
	q["ssao"] = bool(g.get("ssao", true)) and aq < 3
	q["volumetrics"] = bool(g.get("volumetrics", false)) and aq == 0
	q["msaa"] = clampi(int(g.get("msaa", 1)), 0, 2) if aq < 2 else 0
	q["scale"] = clampf(float(g.get("scale", 1.0)) * [1.0, 0.85, 0.75, 0.6, 0.5][clampi(aq, 0, 4)], 0.5, 1.0)
	q["tree_density"] = float(g.get("trees", 1.0)) * (1.3 if t == 3 else 1.0)
	q["draw_distance"] = clampf(float(g.get("distance", 1.0)) * 1.07, 0.5, 1.6)
	return q

static func boat_lod(g: Dictionary) -> int:
	return clampi(tier_of(g), 0, 2)

func apply_settings(g: Dictionary) -> void :
	show_lay = bool(g.get("laylines", true))
	var key: = JSON.stringify([g.get("preset", 2), g.get("shadows", 2), g.get("ssr", true), g.get("ssao", true), g.get("volumetrics", false), g.get("msaa", 1), g.get("scale", 1.0), g.get("trees", 1.0), g.get("distance", 1.0), g.get("aq", 0)])
	if key != gfx_key:
		gfx_key = key;tier = tier_of(g)
		if world: world.set_quality(world_quality(g))
		if fleet:
			fleet.quality = boat_lod(g)
			fleet.shadows_far = 0.0 if int(g.get("shadows", 2)) <= 0 else [90.0, 130.0, 160.0][fleet.quality]
	if world: world.water.mat.set_shader_parameter("gust_view", 1.0 if bool(g.get("gust_view", false)) else 0.0)

func update(dt: float, cam: Camera3D) -> void :
	_frame += 1
	var cp: = cam.global_position
	var t0: = Time.get_ticks_usec()
	if fleet: fleet.helm_view = helm_view;fleet.update(dt, cp)
	var t1: = Time.get_ticks_usec()
	if ro: ro.update(dt, cp)
	var t2: = Time.get_ticks_usec()
	if world and not stage_on: world.update(cam, dt)
	var t3: = Time.get_ticks_usec()
	if race and game and not stage_on:
		var cr: Dictionary = game.chart_race(3000.0)
		_update_ghost(cr);_update_laylines(cr, cp)
	var t4: = Time.get_ticks_usec()
	prof["fleet"] = prof.get("fleet", 0) + t1 - t0;prof["raceobj"] = prof.get("raceobj", 0) + t2 - t1;prof["world"] = prof.get("world", 0) + t3 - t2;prof["lay"] = prof.get("lay", 0) + t4 - t3;prof["n"] = prof.get("n", 0) + 1
	if _frame > 120:   # worst single frame per part (hitches), after the start-up loading
		for kv in [["fleet", t1 - t0], ["world", t3 - t2], ["raceobj", t2 - t1], ["lay", t4 - t3]]: peak[kv[0]] = maxi(int(peak.get(kv[0], 0)), kv[1])
		if t4 - t0 > 8000: peak["over8ms"] = int(peak.get("over8ms", 0)) + 1

func weather() -> Dictionary:
	return world.weather if world else {}

func moored_count() -> int:
	return ro.moored_count() if ro else 0

func stats() -> Dictionary:
	var d: Dictionary = world.stats() if world else {}
	d["boats"] = fleet.boats.size() if fleet else 0;d["moored"] = moored_count();d["tier"] = TIER_NAMES[clampi(tier, 0, 3)]
	if world: d["lantern_vis"] = world.built.lantern_vis;d["night"] = world.sky.night_amount;d["visibility"] = world.weather.get("visibility", 0.0);d["gloom"] = world.weather.get("gloom", 0.0)
	return d



func swap_begin() -> void :
	if world: world.hold()
	if fleet: fleet.api = null
	if ro: ro.api = null
	sim = null

# The player's own paint, from the menu: a stripe colour (0 = none) and a name for the transom and quarters.
func _livery() -> Dictionary:
	if game == null or not game.has_method("get_cfg"): return {}
	var c: Dictionary = game.get_cfg()
	return {"stripe": int(c.get("stripePaint", 0)), "name": String(c.get("boatName", ""))}

func swap_sim(sim_: Object, g: Dictionary) -> bool:
	if world == null or not world.rebind(sim_): return false
	sim = sim_;origin = sim.origin()
	var old: = fleet
	fleet = Fleet.new();fleet.name = "Fleet";
	if old: old.name = "FleetOld";old.clear();old.queue_free()
	add_child(fleet)
	if not fleet.setup({"quality": boat_lod(g), "foam_noise": world.water.foam_tex, "water": world.water, "livery": _livery()}):
		fleet.queue_free();fleet = null;return false
	if ro: ro.api = fleet.api
	gfx_key = "";apply_settings(g)
	return true


func clear() -> void :
	if world: world.release()
	if fleet: fleet.api = null
	if ro: ro.api = null
	sim = null;game = null
	queue_free()


func _update_ghost(cr: Dictionary) -> void :
	if not cr.has("ghost"):
		if _ghost: _ghost.visible = false
		return
	if _ghost == null:
		if _ghost_tried or fleet == null: return
		_ghost_tried = true
		var d: Dictionary = fleet.api.class_preview(String(game.get_cfg().boat), Color(0.75, 0.9, 1.0))
		if d.is_empty(): return
		var mat: = StandardMaterial3D.new();mat.albedo_color = Color(0.72, 0.9, 1.0, 0.34);mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED;mat.cull_mode = BaseMaterial3D.CULL_DISABLED;mat.render_priority = 3
		_ghost = Node3D.new();_ghost.name = "Ghost";add_child(_ghost)
		for k in ["hull", "sails"]:
			var mi: = MeshInstance3D.new();mi.mesh = Fleet.mesh_from(d[k]);mi.material_override = mat;mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF;_ghost.add_child(mi)
	var gp: Vector3 = cr.ghost
	var p: = Vector3(gp.x - origin.x, 0.0, gp.z - origin.y)
	p.y = sim.wave_height(p)
	_ghost.visible = true;_ghost.transform = Transform3D(Basis(Vector3.UP, - gp.y), p)


func _update_laylines(cr: Dictionary, cam: Vector3) -> void :
	var lay: PackedVector2Array = cr.get("laylines", PackedVector2Array())
	if not show_lay or lay.size() < 5:
		if _lay: _lay.visible = false
		return
	if _lay == null:
		_lay_mesh = ImmediateMesh.new();_lay = MeshInstance3D.new();_lay.mesh = _lay_mesh;_lay.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		var mat: = StandardMaterial3D.new();mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED;mat.vertex_color_use_as_albedo = true
		mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA;mat.cull_mode = BaseMaterial3D.CULL_DISABLED;mat.render_priority = 2;mat.disable_fog = true
		_lay.material_override = mat;_lay.custom_aabb = AABB(Vector3(-100000.0, -20, -100000.0), Vector3(200000.0, 60, 200000.0));add_child(_lay)
	_lay.visible = true
	if _frame % 2 == 1 and _lay_mesh.get_surface_count() > 0: return
	var tm: = Vector3(lay[0].x - origin.x, 0.0, lay[0].y - origin.y)
	var me: = Vector3(float(cr.px) - origin.x, 0.0, float(cr.pz) - origin.y)
	var twd: = deg_to_rad(float(cr.twd)); var from: = Vector3(sin(twd), 0.0, - cos(twd))
	var upwind: = (tm - me).dot(from) > 0.0
	var reach: = clampf(tm.distance_to(me) + 350.0, 300.0, 2500.0)
	var lift: = 0.12 + 0.6 * float(sim.env().hs)
	_lay_mesh.clear_surfaces();_lay_mesh.surface_begin(Mesh.PRIMITIVE_TRIANGLES)
	for k in 2:
		var idx: = (1 if upwind else 3) + k
		var e: = Vector3(lay[idx].x - origin.x, 0.0, lay[idx].y - origin.y)
		var dir: = (e - tm).normalized(); var side: = Vector3( - dir.z, 0.0, dir.x)
		var col: = Color(0.35, 1.0, 0.45) if k == 0 else Color(1.0, 0.42, 0.36)
		var prev_l: = Vector3.ZERO; var prev_r: = Vector3.ZERO; var prev_a: = 0.0
		var n: = 64
		for i in n + 1:
			var f: = float(i) / n
			var p: = tm + dir * (3.0 + reach * f);p.y = sim.wave_height(p) + lift
			var w: = clampf(cam.distance_to(p) * 0.0032, 0.1, 2.5)
			var a: = 0.55 * (1.0 - smoothstep(0.8, 1.0, f)) * smoothstep(0.0, 0.02, f)
			var l: = p - side * w; var r: = p + side * w
			if i > 0:
				_lay_mesh.surface_set_color(Color(col, prev_a));_lay_mesh.surface_add_vertex(prev_l)
				_lay_mesh.surface_set_color(Color(col, prev_a));_lay_mesh.surface_add_vertex(prev_r)
				_lay_mesh.surface_set_color(Color(col, a));_lay_mesh.surface_add_vertex(l)
				_lay_mesh.surface_set_color(Color(col, prev_a));_lay_mesh.surface_add_vertex(prev_r)
				_lay_mesh.surface_set_color(Color(col, a));_lay_mesh.surface_add_vertex(r)
				_lay_mesh.surface_set_color(Color(col, a));_lay_mesh.surface_add_vertex(l)
			prev_l = l;prev_r = r;prev_a = a
	_lay_mesh.surface_end()
