extends Control
# A small moving picture seen from above, for the sailing school. A scene is a Dictionary:
#   wind     degrees the wind blows FROM (0 = from the top of the picture); or [from, to] to swing during the loop
#   boats    [{name, col, path: [[x, y, heading], ...], tag?}]   x 0..100 across, y 0..60 down, heading 0 = up the picture
#   marks    [{x, y, col?, zone?}]         zone = radius of the dashed circle round it
#   lines    [{a: [x, y], b: [x, y], col?, dash?}]
#   notes    [{x, y, text, col?}]
#   time     seconds for one pass (default 6); the picture then holds for a moment and starts again
const T: = preload("res://ui/theme.gd")
var scene: = {}
var t: = 0.0

func set_scene(s: Dictionary) -> void :
	scene = s;t = 0.0;queue_redraw()

func _process(dt: float) -> void :
	if not is_visible_in_tree() or scene.is_empty(): return
	t += dt;queue_redraw()

func _c(v, fallback: Color) -> Color:
	return Color(String(v)) if v is String else (v if v is Color else fallback)

func _k() -> float:
	return minf(size.x / 100.0, size.y / 60.0)

func _p(x: float, y: float) -> Vector2:
	var k: = _k();return Vector2((size.x - 100.0 * k) / 2 + x * k, (size.y - 60.0 * k) / 2 + y * k)

func _phase() -> float:
	var dur: float = scene.get("time", 6.0); var u: = fmod(t, dur + 2.2) / dur
	return clampf(u, 0.0, 1.0)

func _wind(u: float) -> float:
	var w = scene.get("wind", 0.0)
	if w is Array: return lerpf(float(w[0]), float(w[1]), smoothstep(0.25, 0.6, u))
	return float(w)

func _txt(p: Vector2, s: String, sz: int, col: Color, align: = 0, is_bold: = false) -> void :
	var f: Font = T.bold if is_bold else T.font; var w: = f.get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, sz).x
	draw_string(f, Vector2(p.x - (w * 0.5 if align == 1 else (w if align == 2 else 0.0)), p.y + f.get_ascent(sz) * 0.5), s, HORIZONTAL_ALIGNMENT_LEFT, -1, sz, col)

func _at(path: Array, u: float) -> Array:
	if path.size() == 1: return [float(path[0][0]), float(path[0][1]), float(path[0][2])]
	var f: = u * (path.size() - 1); var i: = mini(int(f), path.size() - 2); var v: = f - i
	var a: Array = path[i]; var b: Array = path[i + 1]
	return [lerpf(a[0], b[0], v), lerpf(a[1], b[1], v), rad_to_deg(lerp_angle(deg_to_rad(a[2]), deg_to_rad(b[2]), smoothstep(0.0, 1.0, v)))]

func _draw() -> void :
	draw_style_box(T.box(Color("12384f"), 10, T.LINE, 1, 0), Rect2(Vector2.ZERO, size))
	if scene.is_empty(): return
	var k: = _k(); var u: = _phase(); var wind: = _wind(u)
	# faint streaks lying along the wind
	var wd: = Vector2(sin(deg_to_rad(wind)), - cos(deg_to_rad(wind)))   # towards where it comes from
	for i in 14:
		var c: = _p(fposmod(i * 37.0 + 11.0, 100.0), fposmod(i * 23.0 + 7.0, 60.0))
		draw_line(c - wd * 9, c + wd * 9, Color(1, 1, 1, 0.05), 2.0, true)
	for ln in scene.get("lines", []):
		var a: = _p(ln.a[0], ln.a[1]); var b: = _p(ln.b[0], ln.b[1]); var lc: Color = _c(ln.get("col"), Color(1, 1, 1, 0.55))
		if ln.get("dash", false): draw_dashed_line(a, b, lc, 2.0, 8.0)
		else: draw_line(a, b, lc, 2.5, true)
	for m in scene.get("marks", []):
		var mp: = _p(m.x, m.y)
		if m.has("zone"):
			var r: float = float(m.zone) * k
			for s in 36:
				if s % 2 == 0: draw_arc(mp, r, TAU * s / 36.0, TAU * (s + 1) / 36.0, 4, Color(1, 1, 1, 0.5), 1.5, true)
		draw_circle(mp, 1.3 * k, Color("10202c"));draw_circle(mp, 1.0 * k, _c(m.get("col"), Color("f2a03d")))
	# the boats' tracks so far, then the boats
	for bt in scene.get("boats", []):
		var path: Array = bt.path; var col: Color = _c(bt.get("col"), Color.WHITE)
		if path.size() > 1:
			var pts: = PackedVector2Array()
			for s in 41:
				var q: = _at(path, u * s / 40.0);pts.push_back(_p(q[0], q[1]))
			draw_polyline(pts, Color(col, 0.35), 2.0, true)
	for bt in scene.get("boats", []):
		var q: = _at(bt.path, u);_boat(_p(q[0], q[1]), q[2], wind, _c(bt.get("col"), Color.WHITE), String(bt.get("name", "")), bool(bt.get("tag", false)), k)
	for n in scene.get("notes", []): _txt(_p(n.x, n.y), n.text, 14, _c(n.get("col"), Color(1, 1, 1, 0.85)), 1, true)
	# the wind arrow, top left
	var o: = Vector2(46, 46); var blow: = - wd
	draw_circle(o, 34, Color(0.04, 0.09, 0.13, 0.75))
	draw_line(o - blow * 20, o + blow * 12, T.TXT, 3.0, true)
	var hd: = o + blow * 22; var pp: = Vector2( - blow.y, blow.x)
	draw_colored_polygon(PackedVector2Array([hd, hd - blow * 12 + pp * 7, hd - blow * 12 - pp * 7]), T.TXT)
	_txt(Vector2(46, 92), "WIND", 12, T.DIM, 1, true)

func _boat(c: Vector2, hdg: float, wind: float, col: Color, name_: String, tag: bool, k: float) -> void :
	var L: = 8.0 * k; var h: = deg_to_rad(hdg); var f: = Vector2(sin(h), - cos(h)); var r: = Vector2( - f.y, f.x)
	var hull: = PackedVector2Array()
	for sgn in [1.0, -1.0]:
		for i in 9:
			var j: int = i if sgn > 0 else 8 - i; var y: = -0.5 + j / 8.0     # stern -0.5 .. bow 0.5
			var w: = 0.19 * sqrt(clampf((0.5 - y) / 0.55, 0.0, 1.0)) * (0.82 + 0.18 * clampf((y + 0.5) / 0.3, 0.0, 1.0))
			hull.push_back(c + f * y * L + r * sgn * w * L)
	draw_colored_polygon(hull, col);draw_polyline(hull, Color("10202c"), 1.5, true)
	# the sail: out on the side away from the wind, wider the further the boat points from the wind
	var twa: = wrapf(wind - hdg, -180.0, 180.0)            # > 0: wind over the starboard (right-hand) side
	var out: = deg_to_rad(clampf(absf(twa) * 0.6, 16.0, 85.0)) * (1.0 if twa > 0 else -1.0)
	var mast: = c + f * 0.12 * L; var boom: = ( - f).rotated(out)
	var s_end: = mast + boom * 0.52 * L; var belly: = mast + boom * 0.27 * L + r * ( - 0.06 if twa > 0 else 0.06) * L
	draw_polyline(PackedVector2Array([mast, belly, s_end]), Color("f4f7f9"), 4.0, true)
	draw_circle(mast, 0.045 * L, Color("10202c"))
	# the name sits just to windward of the boat, clear of the sail
	var up: = Vector2(sin(deg_to_rad(wind)), - cos(deg_to_rad(wind)))
	if name_ != "": _txt(c + up * 0.62 * L, name_, int(clampf(2.8 * k, 13, 22)), col.lightened(0.25), 1, true)
	if tag:
		var luffing: = absf(twa) < 25.0
		_txt(c + Vector2(0, L * 0.72 + 4), "head to wind" if luffing else ("starboard tack" if twa > 0 else "port tack"), 12, Color(1, 1, 1, 0.8), 1)
