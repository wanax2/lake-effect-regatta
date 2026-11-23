extends SceneTree
func _init():
	var g = ClassDB.instantiate("LfxGame"); g.boot(OS.get_environment("LFX_DATA") + "/")
	g.set_cfg({"boat": OS.get_environment("LFX_BOAT")}); g.start_race(); var simref = g.get_sim()
	var b = ClassDB.instantiate("LfxBoats"); b.ready()
	var out = PackedFloat32Array()
	for k in 240:
		g.step(1.0/60.0)
		if k % 40 == 39:
			for i in b.count():
				var d: Dictionary = b.sails(i)
				for p in d.v: out.append(p.x); out.append(p.y); out.append(p.z)
	var f = FileAccess.open(OS.get_environment("LFX_OUT"), FileAccess.WRITE); f.store_buffer(out.to_byte_array()); f.close()
	printerr("dumped ", out.size())
	quit()
