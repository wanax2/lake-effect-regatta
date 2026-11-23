extends Node3D












signal lightning(distance_m: float, serial: int)
signal venue_ready()

const Terrain = preload("res://world/world_terrain.gd")
const Built = preload("res://world/world_built.gd")
const Water = preload("res://world/world_water.gd")
const SkyFx = preload("res://world/world_sky.gd")




const TIERS: = {
	"low": {"shadows": 1, "ssr": 0, "ssao": false, "volumetrics": false, "msaa": 0, "taa": false, "fxaa": true, "scale": 0.77, "tree_density": 0.45, "draw_distance": 0.7, "tree_near": 150.0, "glow": false, "water_rings": 150, "terrain_n": 64, "buildings": 0}, 
	"medium": {"shadows": 2, "ssr": 14, "ssao": true, "volumetrics": false, "msaa": 1, "taa": false, "fxaa": true, "scale": 1.0, "tree_density": 0.8, "draw_distance": 1.0, "tree_near": 240.0, "glow": true, "water_rings": 200, "terrain_n": 96, "buildings": 1}, 
	"high": {"shadows": 3, "ssr": 24, "ssao": true, "volumetrics": false, "msaa": 1, "taa": false, "fxaa": true, "scale": 1.0, "tree_density": 1.0, "draw_distance": 1.25, "tree_near": 330.0, "glow": true, "water_rings": 224, "terrain_n": 128, "buildings": 2}, 
	"ultra": {"shadows": 3, "ssr": 40, "ssao": true, "volumetrics": true, "msaa": 2, "taa": false, "fxaa": false, "scale": 1.0, "tree_density": 1.3, "draw_distance": 1.5, "tree_near": 450.0, "glow": true, "water_rings": 256, "terrain_n": 128, "buildings": 2}, 
}

var sim: Object
var lw: Object
var quality: Dictionary = TIERS["medium"].duplicate()
var quality_name: = "medium"
var weather: Dictionary = {}
var peak: = {}   # worst frame (usec) per part, and how many frames over 4 ms
var venue: Dictionary = {}
var terrain: Node3D
var built: Node3D
var water: Node3D
var sky: Node3D
var detail_tex: NoiseTexture2D
var detail_n_tex: NoiseTexture2D
var last_serial: = -1
var cam_pos: = Vector3.ZERO
var ready_ok: = false
var chunk_ms: Array = []

static func noise_tex(size: int, freq: float, normal: = false, seed_: = 1, octaves: = 5, bump: = 6.0) -> NoiseTexture2D:
	var n: = FastNoiseLite.new();n.noise_type = FastNoiseLite.TYPE_SIMPLEX_SMOOTH;n.frequency = freq;n.seed = seed_
	n.fractal_type = FastNoiseLite.FRACTAL_FBM;n.fractal_octaves = octaves
	var t: = NoiseTexture2D.new();t.width = size;t.height = size;t.seamless = true;t.noise = n;t.generate_mipmaps = true
	t.as_normal_map = normal;t.bump_strength = bump
	return t

func setup(sim_: Object, opts: Dictionary = {}) -> bool:
	sim = sim_
	if not ClassDB.class_exists("LfxWorld"):
		push_error("LfxWorld is missing from the simulation library");return false
	lw = ClassDB.instantiate("LfxWorld")
	if not lw.attach(sim): return false
	venue = lw.venue()
	var q = opts.get("quality", "medium")
	if q is String and TIERS.has(q): quality = TIERS[q].duplicate();quality_name = q
	elif q is Dictionary: quality.merge(q, true);quality_name = "custom"
	detail_tex = noise_tex(256, 0.05, false, 5, 4)
	detail_n_tex = noise_tex(256, 0.04, true, 17, 4, 5.0)
	sky = SkyFx.new();sky.name = "Sky";add_child(sky);sky.setup(self, opts)
	water = Water.new();water.name = "Water";add_child(water);water.setup(self)
	terrain = Terrain.new();terrain.name = "Terrain";add_child(terrain);terrain.setup(self)
	built = Built.new();built.name = "Built";add_child(built);built.setup(self)
	if opts.has("cloud") and float(opts.cloud) > 0.0: lw.set_weather({"cloud": float(opts.cloud)})
	apply_quality()
	ready_ok = true
	venue_ready.emit()
	return true


func set_quality(q) -> void :
	if q is String and TIERS.has(q): quality = TIERS[q].duplicate();quality_name = q
	elif q is Dictionary: quality.merge(q, true);quality_name = "custom"
	if ready_ok: apply_quality()

func apply_quality() -> void :
	sky.apply_quality(quality);water.apply_quality(quality);terrain.apply_quality(quality);built.apply_quality(quality)

func set_weather(cfg: Dictionary) -> void :
	if lw: lw.set_weather(cfg)


func weather_preset(name_: String) -> void :
	match name_:
		"overcast": set_weather({"cloud": 0.95})
		"rain": set_weather({"cloud": 1.0, "rain": 6.0})
		"fog": set_weather({"cloud": 0.5, "fog_vis": 450.0})
		"fogbank": set_weather({"cloud": 0.3, "fog_vis": 1400.0})
		"haze": set_weather({"fog_vis": 4000.0})
		"squall": set_weather({"cloud": 0.6, "front_eta": 280.0, "front_from": 285.0, "squall": 0.8, "storm": false})
		"storm": set_weather({"cloud": 0.7, "front_eta": 330.0, "front_from": 285.0, "squall": 0.9, "storm": true})
		"storm_near": set_weather({"cloud": 0.8, "front_eta": 45.0, "front_from": 285.0, "squall": 0.9, "storm": true})
		"storm_over": set_weather({"cloud": 0.9, "front_eta": -60.0, "front_from": 285.0, "squall": 0.9, "storm": true})


func prime(pos: Vector3, max_ms: = 20000) -> int:
	var t0: = Time.get_ticks_msec()
	terrain.want(pos)
	while not terrain.near_complete() and Time.get_ticks_msec() - t0 < max_ms:
		_poll(64);OS.delay_msec(1)
	_poll(64)
	return Time.get_ticks_msec() - t0

func _poll(n: int) -> void :
	for r in lw.poll(n):
		if int(r.kind) == 1: water.depth_result(r)
		elif int(r.kind) == 0:
			chunk_ms.append(float(r.ms))
			if chunk_ms.size() > 200: chunk_ms.pop_front()
			terrain.chunk_result(r)

func update(cam: Camera3D, dt: float) -> void :
	if not ready_ok or sim == null: return
	cam_pos = cam.global_position
	weather = lw.weather(cam_pos)
	if int(weather.flash_serial) != last_serial:
		if last_serial >= 0: lightning.emit(float(weather.flash_dist), int(weather.flash_serial))
		last_serial = int(weather.flash_serial)
	var q0: = Time.get_ticks_usec()
	sky.update(cam, dt, weather)
	var q1: = Time.get_ticks_usec()
	terrain.update(cam_pos, dt, weather)
	var q2: = Time.get_ticks_usec()
	_poll(2)
	var q3: = Time.get_ticks_usec()
	water.update(cam_pos, dt, weather)
	var q4: = Time.get_ticks_usec()
	built.update(cam_pos, dt, weather)
	var q5: = Time.get_ticks_usec()
	for kv in [["sky", q1 - q0], ["terrain", q2 - q1], ["chunks", q3 - q2], ["water", q4 - q3], ["built", q5 - q4]]:
		peak[kv[0]] = maxi(int(peak.get(kv[0], 0)), kv[1])
		if kv[1] > 4000: peak[kv[0] + "_n4ms"] = int(peak.get(kv[0] + "_n4ms", 0)) + 1




func hold() -> void :
	if lw: lw.hold()
	sim = null;water.sim = null

func rebind(sim_: Object) -> bool:
	if lw == null or not lw.rebind(sim_): return false
	sim = sim_;water.sim = sim_
	return true

func release() -> void :
	ready_ok = false
	if lw: lw.detach()


func berths() -> Array:
	return built.berths if built else []


func cottage_docks() -> Array:
	return terrain.dock_transforms() if terrain else []

func ground_height(pos: Vector3) -> float:
	return lw.height(pos) if lw else 0.0


func stats() -> Dictionary:
	var avg: = 0.0; var mx: = 0.0
	for m in chunk_ms: avg += m;mx = max(mx, m)
	if chunk_ms.size() > 0: avg /= chunk_ms.size()
	return {"quality": quality_name, "chunks": terrain.chunks.size(), "chunk_ms_avg": avg, "chunk_ms_max": mx, "trees": terrain.tree_count, "trees_check": terrain.count_trees(), "pending": lw.pending(), 
		"draw_calls": Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME), "primitives": Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME), 
		"objects": Performance.get_monitor(Performance.RENDER_TOTAL_OBJECTS_IN_FRAME), "video_mem_mb": Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / 1048576.0, 
		"fps": Engine.get_frames_per_second(), "buildings": built.building_count, "lights": built.lights.size()}
