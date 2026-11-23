extends SceneTree
# Heights of the coarse terrain levels against the exact ground (LfxWorld.height) over a 6 km square.
func _init():
	var g = ClassDB.instantiate("LfxGame"); g.boot(OS.get_environment("LFX_DATA") + "/"); g.start_race(); var simref = g.get_sim()
	var w = ClassDB.instantiate("LfxWorld"); w.attach(simref)
	var id = 0
	for lv in [1, 2]:
		var sz: float = [960.0, 3840.0, 15360.0][lv]
		for j in range(-1, 1): for i in range(-1, 1):
			w.request_chunk(id, i * sz, j * sz, sz, 64, lv, 1.0, false); id += 1
	var got = 0
	while got < id:
		for c in w.poll(8):
			got += 1
			var n: int = c.n; var res: float = c.size / n; var worst = 0.0; var wp = Vector3.ZERO; var low = 0
			for k in range(0, c.v.size(), 7):
				var p: Vector3 = c.v[k] + Vector3(c.x0, 0, c.z0)
				var h: float = w.height(p)
				if h > 5.0 and p.y < h - 15.0: low += 1
				if h - p.y > worst: worst = h - p.y; wp = p
			printerr("level ", c.level, " at ", c.x0, ",", c.z0, "  lowest by ", snappedf(worst, 0.1), " m at ", wp, "  samples >15 m low: ", low)
		OS.delay_msec(5)
	quit()
