extends Control



const T: = preload("res://ui/theme.gd")
var hist: = PackedFloat32Array()
var sim_ms: = 0.0
var extra: = ""

func _ready() -> void :
	mouse_filter = Control.MOUSE_FILTER_IGNORE;set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);visible = false;z_index = 50

func _process(dt: float) -> void :
	if not visible: return
	hist.append(dt * 1000.0)
	if hist.size() > 180: hist.remove_at(0)
	queue_redraw()

func _draw() -> void :
	var avg: = 0.0; var worst: = 0.0
	for x in hist: avg += x;worst = maxf(worst, x)
	avg /= maxf(1.0, hist.size())
	var rs: = RenderingServer
	var lines: = ["%d fps   %.1f ms avg   %.1f ms worst" % [Engine.get_frames_per_second(), avg, worst], 
		"sim step %.2f ms   script %.2f ms   physics %.2f ms" % [sim_ms, Performance.get_monitor(Performance.TIME_PROCESS) * 1000.0, Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS) * 1000.0], 
		"draw calls %d   primitives %s   objects %d" % [rs.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME), String.num_uint64(rs.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME)), rs.get_rendering_info(RenderingServer.RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME)], 
		"video mem %.0f MB   textures %.0f MB   nodes %d" % [rs.get_rendering_info(RenderingServer.RENDERING_INFO_VIDEO_MEM_USED) / 1048576.0, rs.get_rendering_info(RenderingServer.RENDERING_INFO_TEXTURE_MEM_USED) / 1048576.0, Performance.get_monitor(Performance.OBJECT_NODE_COUNT)], 
		"%s   %s" % [RenderingServer.get_video_adapter_name(), extra]]
	var w: = 0.0
	for l in lines: w = maxf(w, T.font.get_string_size(l, HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x)
	var x: = 14.0; var hh: = lines.size() * 20.0 + 70.0; var y: = size.y * 0.5 - hh * 0.5
	draw_rect(Rect2(x, y, w + 24, hh), Color(0.02, 0.035, 0.05, 0.8))
	for i in lines.size(): draw_string(T.font, Vector2(x + 12, y + 22 + i * 20), lines[i], HORIZONTAL_ALIGNMENT_LEFT, -1, 14, Color("ffe08a") if i == 0 else T.TXT)
	var gy: = y + hh - 10.0; var gw: = (w + 4) / 180.0
	draw_line(Vector2(x + 10, gy - 16.7), Vector2(x + w + 14, gy - 16.7), Color(1, 1, 1, 0.25), 1)
	for i in hist.size():
		var v: = minf(hist[i], 50.0);draw_rect(Rect2(x + 10 + i * gw, gy - v, maxf(gw, 1.0), v), T.GOOD if hist[i] < 17.5 else (T.WARN if hist[i] < 34 else T.BAD))
