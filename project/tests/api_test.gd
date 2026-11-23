# Headless check of the extension API: boot, race, world builder, boats. Prints timings; exits 1 on any failure.
#   LFX_DATA=<data> godot --headless --path project --script res://tests/api_test.gd
extends SceneTree
var fails: = 0
func ok(c: bool, what: String) -> void:
	if not c: fails += 1; print("FAIL ", what)
func _init() -> void:
	var g = ClassDB.instantiate("LfxGame")
	var r: Dictionary = g.boot(OS.get_environment("LFX_DATA") + "/")
	ok(r.ok, "boot " + str(r.get("msg", "")))
	var info: Dictionary = g.menu_info(); var cfg: Dictionary = g.get_cfg()
	ok(cfg.has("month") and cfg.has("liveWx"), "cfg keys")
	print("venues ", info.venues.size(), " boats ", info.boats.size())
	if OS.get_environment("LFX_BOAT") != "": g.set_cfg({"boat": OS.get_environment("LFX_BOAT")})
	if OS.get_environment("LFX_PORT") != "": g.set_cfg({"port": int(OS.get_environment("LFX_PORT"))})
	var t0: = Time.get_ticks_msec()
	ok(g.start_race(), "start_race " + str(g.last_error()))
	print("start_race ms ", Time.get_ticks_msec() - t0)
	var sim = g.get_sim()
	var w = ClassDB.instantiate("LfxWorld"); ok(w.attach(sim), "world attach")
	print("venue ", w.venue())
	t0 = Time.get_ticks_msec()
	var id: = 0
	for lv in 3:
		var sz: float = [960.0, 3840.0, 15360.0][lv]
		for j in 2: for i in 2:
			w.request_chunk(id, (i - 1) * sz, (j - 1) * sz, sz, 96, lv, 1.0, lv == 0); id += 1
	w.request_depth(100, 0, 0, 4000, 128)
	var got: = 0; var trees: = 0; var props: = 0
	while got < id + 1 and Time.get_ticks_msec() - t0 < 60000:
		for c in w.poll(8):
			got += 1
			if c.kind == 0:
				ok(c.v.size() == 97 * 97 and c.i.size() == 96 * 96 * 6, "chunk arrays")
				if c.level == 0:
					trees += int(c.trees); props += c.rocks.size() / 16 + c.reeds.size() / 16 + c.docks.size() / 16 + c.houses.size() / 16
			else: ok(c.grid.size() == 128 * 128, "depth grid")
		OS.delay_msec(5)
	ok(got == id + 1, "all chunks back %d/%d" % [got, id + 1])
	print("chunks ms ", Time.get_ticks_msec() - t0, " trees ", trees, " edge props ", props)
	for k in 8: ok(w.prop_mesh(k).v.size() > 0, "prop_mesh %d" % k)
	t0 = Time.get_ticks_msec(); var hb: Dictionary = w.harbours(6000.0, 120)
	print("harbours ms ", Time.get_ticks_msec() - t0, " features ", hb.get("features", 0), " berths ", hb.berths.size(), " lights ", hb.lights.size())
	t0 = Time.get_ticks_msec(); var lm: Dictionary = w.landmarks(40000.0)
	print("landmarks ms ", Time.get_ticks_msec() - t0, " lights ", lm.lights.size())
	t0 = Time.get_ticks_msec(); var sc: Dictionary = w.scenery(1, 1500.0)
	print("scenery ms ", Time.get_ticks_msec() - t0, " ", sc.get("stats", {}))
	var wx: Dictionary = w.weather(Vector3.ZERO); ok(wx.has("sun_elev") and wx.has("fog_drift"), "weather keys")
	print("weather tws ", wx.tws, " cloud ", wx.cloud, " vis ", wx.visibility)
	var ff: PackedFloat32Array = w.fog_field(0, 0, 16000, 32); ok(ff.size() == 1024, "fog field")
	var fmax: = 0.0
	for x in ff: fmax = maxf(fmax, x)
	print("fog base ", wx.fog_base, " field max ", fmax, " (1/m; 0 = clear)")
	var b = ClassDB.instantiate("LfxBoats"); ok(b.ready(), "boats ready")
	var n: int = b.count(); print("boats ", n)
	for i in n: ok(b.model_data(i).has("hull"), "model_data %d" % i)
	var mesh: = ArrayMesh.new(); var sails_us: = 0; var step_us: = 0
	for f in 600:
		var q: = Time.get_ticks_usec(); g.step(1.0 / 60.0); step_us += Time.get_ticks_usec() - q
		q = Time.get_ticks_usec()
		for i in n: b.frame(i)
		b.sails_into(0, mesh)
		sails_us += Time.get_ticks_usec() - q
		if f % 60 == 0: b.wake(Vector3.ZERO, 1.0 / 60.0)
	print("10 s: step %.2f ms/frame, frames+player sails %.2f ms/frame" % [step_us / 600000.0, sails_us / 600000.0])
	var h: Dictionary = g.hud(); ok(h.size() > 10, "hud")
	print("hud speed ", h.get("speed", -1), " clock ", h.get("clock_text", ""))
	w.detach(); g.end_race()
	print("RESULT ", "PASS" if fails == 0 else "FAIL %d" % fails)
	quit(0 if fails == 0 else 1)
