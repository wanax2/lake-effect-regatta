extends SceneTree
func _init():
	var g = ClassDB.instantiate("LfxGame"); g.boot(OS.get_environment("LFX_DATA") + "/"); g.set_cfg({"port": 2}); g.start_race(); var simref = g.get_sim()
	var w = ClassDB.instantiate("LfxWorld"); w.attach(simref)
	for k in 300: g.step(0.1)
	printerr("CLEAR ", w.weather(Vector3.ZERO))
	w.set_weather({"cloud": 0.8, "front_eta": 45.0, "front_from": 285.0, "squall": 0.9, "storm": true})
	printerr("STORM ", w.weather(Vector3.ZERO))
	w.detach(); quit()
