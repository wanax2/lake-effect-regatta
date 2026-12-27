# The AI at the player's helm through a race, a line a minute:  LFX_DATA=<data> LFX_PORT=15 godot --headless --path project -s tests/helm_probe.gd
extends SceneTree
func _init() -> void:
	var g = ClassDB.instantiate("LfxGame"); g.boot(OS.get_environment("LFX_DATA") + "/")
	var port: = int(OS.get_environment("LFX_PORT")) if OS.get_environment("LFX_PORT") != "" else 15
	var boat: = OS.get_environment("LFX_BOAT") if OS.get_environment("LFX_BOAT") != "" else "j70"
	g.set_cfg({"port": port, "boat": boat, "fleet": 5, "aiWatch": true, "laps": 1, "mode": "buoy", "tod": 2}); g.start_race()
	var next: = -1e9
	for k in 4000:
		g.step(1.0)
		var h: Dictionary = g.hud()
		if float(h.clock) >= next:
			next = float(h.clock) + 60.0
			print("%6.0f rank %d u %.1f tgt %3.0f%% twa %4.0f tws %4.1f | %s" % [float(h.clock), int(h.get("rank", 0)), float(h.speed), float(h.target_pct), float(h.twa), float(h.tws), String(h.get("coach", "")).substr(0, 70)])
		if h.finished: break
	var r: Dictionary = g.results(); print(r.title, " | ", r.get("notes", []))
	quit()
