# Times LfxGame.tactics() as the tactics view calls it:  LFX_DATA=<data> godot --headless --path project -s tests/tac_bench.gd
extends SceneTree
func _init() -> void:
	var g = ClassDB.instantiate("LfxGame"); g.boot(OS.get_environment("LFX_DATA") + "/")
	g.set_cfg({"port": 15, "boat": "j70", "fleet": 7}); g.start_race()
	for k in 60: g.step(1.0 / 60.0)
	var cr: Dictionary = g.chart_race(1000.0)
	var t0: = Time.get_ticks_usec()
	for k in 300:
		g.step(1.0 / 60.0); g.tactics(cr.px, cr.pz, 1400.0, 21)
	var t1: = Time.get_ticks_usec()
	for k in 300: g.step(1.0 / 60.0)
	var t2: = Time.get_ticks_usec()
	print("tactics() ms per call: %.3f   (step alone %.3f ms)" % [((t1 - t0) - (t2 - t1)) / 300000.0, (t2 - t1) / 300000.0])
	quit()
