extends SceneTree
func _init():
	var g = ClassDB.instantiate("LfxGame"); g.boot(OS.get_environment("LFX_DATA") + "/")
	var cls = OS.get_environment("LFX_BOAT")
	if cls != "": g.set_cfg({"boat": cls})
	g.start_race(); var simref = g.get_sim()
	var b = ClassDB.instantiate("LfxBoats"); b.ready()
	for k in 300: g.step(1.0/60.0)
	var meshes = []
	for i in b.count(): meshes.append(ArrayMesh.new())
	var tot = []; tot.resize(b.count()); tot.fill(0)
	for f in int(OS.get_environment("LFX_N") if OS.get_environment("LFX_N") != "" else "200"):
		g.step(1.0/60.0)
		for i in b.count():
			var q = Time.get_ticks_usec(); b.sails_into(i, meshes[i]); tot[i] += Time.get_ticks_usec() - q
	var verts = []
	for m in meshes: verts.append(m.surface_get_array_len(0) if m.get_surface_count() > 0 else 0)
	printerr("boat ", g.get_cfg().boat, " us/boat ", tot.map(func(x): return x / max(1, int(OS.get_environment("LFX_N") if OS.get_environment("LFX_N") != "" else "200"))), " verts ", verts)
	quit()
