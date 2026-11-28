extends SceneTree
func _init():
	var g = ClassDB.instantiate("LfxGame"); g.boot(OS.get_environment("LFX_DATA") + "/")
	var info = g.menu_info()
	for v in info.venues: printerr("V ", v.get("id"), " | ", v.get("name"), " | ", v.get("lake"), " | ", v.get("group", ""))
	for r in info.races: printerr("R ", r.id, " | ", r.name)
	printerr("CFG ", g.get_cfg())
	quit()
