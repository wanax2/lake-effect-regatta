extends Control
# The tactics view: the race seen from straight above, drawn in 2D from the same simulation the 3D view shows.
# Wind up the screen by default, so a shift is something you see: the arrows swing, the laylines and the ladder
# rung through your boat swing with them. Drawn here: the chart (land, depths), the wind as arrows over patches
# (darker = more wind), wind shadows, the course, laylines, the zone, every boat with its sail and track, who must
# keep clear near you, and whether you are lifted or headed.
const T: = preload("res://ui/theme.gd")

var game: Object
var wind_up: = true
var follow: = true
var cx: = 0.0
var cz: = 0.0
var span: = 900.0            # metres across the shorter side of the screen
var rot: = 0.0
var d: = {}                  # LfxGame.tactics()
var race: = {}               # LfxGame.chart_race()
var tex: ImageTexture
var bg: TextureRect           # the chart, drawn behind everything through its own shader
var tex_c: = Vector2.ZERO
var tex_span: = 0.0
var req_c: = Vector2.ZERO
var req_span: = 0.0
var trails: Array = []
var trail_t: = -1e9
var last_time: = -1e9
var placed: Array[Vector2] = []
var labels: Array = []       # LfxGame.map_labels(): place names for the map
var buttons: Array = []      # [[Rect2, what]] the on-screen zoom buttons, as drawn
var top_inset: = 100.0       # room the HUD takes at the top
# Tilting: straight down the view is a flat drawing. Tilted, a camera looks at the same spot from the side: the real
# boat models stand on the chart (main.gd builds that scene) and everything here is drawn where the camera sees it.
var tilt: = 0.0              # radians from straight down
var tilt_to: = 0.0
var turn: = 0.0              # the view turned about the vertical, on top of wind-up / north-up
var cam3: Camera3D
var origin: = Vector2.ZERO   # where the 3D scene's origin is, in world metres
const TILT_MAX: = 1.12
const FOV: = 30.0
const WN: = 21
const BOAT_COLS: = ["5aa9e6", "e5786d", "8fd18a", "c9a0e8", "f0a868", "7fd6d0", "e3c36b", "b8c4cf", "e58fb3", "9db4f0", "c0d77a", "d99f8a", "8bc6e8", "d6b3e6"]

func _ready() -> void :
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);mouse_filter = Control.MOUSE_FILTER_IGNORE;visible = false;clip_contents = true
	bg = TextureRect.new();bg.show_behind_parent = true;bg.mouse_filter = Control.MOUSE_FILTER_IGNORE;bg.expand_mode = TextureRect.EXPAND_IGNORE_SIZE;bg.stretch_mode = TextureRect.STRETCH_SCALE
	var sm: = ShaderMaterial.new();sm.shader = load("res://shaders/tactics_chart.gdshader");bg.material = sm;add_child(bg)

func reset(course_len: float, distance_race: bool) -> void :
	follow = true;trails = [];trail_t = -1e9;last_time = -1e9;req_span = 0.0;tex = null;tilt = 0.0;tilt_to = 0.0;turn = 0.0
	span = 12000.0 if distance_race else (clampf(course_len * 0.3, 200.0, 600.0) if course_len > 0.0 else 350.0)

func zoom(f: float) -> void :
	span = clampf(span * exp(f), 120.0, 120000.0)

func pan_px(v: Vector2) -> void :
	var w: = (v / _sc()).rotated( - rot);cx -= w.x;cz -= w.y;follow = false

func in3d() -> bool:
	return tilt > 0.004 and cam3 != null

# tilt (and turn) the view; the first tilt comes in close enough to see the boats as boats
func tilt_by(dv: float, dturn: = 0.0) -> void :
	if tilt_to <= 0.0 and dv > 0.0 and span > 320.0: span = 320.0
	tilt_to = clampf(tilt_to + dv, 0.0, TILT_MAX);turn = wrapf(turn + dturn, - PI, PI)

func flat() -> void :
	tilt_to = 0.0;turn = 0.0

func step_tilt(dt: float) -> void :
	tilt = lerpf(tilt, tilt_to, clampf(dt * 10.0, 0.0, 1.0))
	if absf(tilt - tilt_to) < 0.002: tilt = tilt_to

# where the camera for the tilted view stands: over the view's centre, far enough back to show `span` metres
func camera_xform() -> Transform3D:
	var h: = span * maxf(size.y, 1.0) / maxf(minf(size.x, size.y), 1.0) / (2.0 * tan(deg_to_rad(FOV) * 0.5))
	var b: = Basis(Vector3.UP, rot) * Basis(Vector3.RIGHT, - PI / 2.0 + tilt)
	return Transform3D(b, Vector3(cx - origin.x, 0.0, cz - origin.y) + b.z * h)

func _sc() -> float:
	return minf(size.x, size.y) / span

func _p(wx: float, wz: float, wy: = 0.0) -> Vector2:
	if in3d(): return get_global_transform_with_canvas().affine_inverse() * cam3.unproject_position(Vector3(wx - origin.x, wy, wz - origin.y))
	return Vector2(size.x / 2, size.y / 2 + top_inset * 0.25) + (Vector2(wx - cx, wz - cz) * _sc()).rotated(rot)

func _dir(deg: float) -> Vector2:      # the screen direction of a compass bearing
	return Vector2(sin(deg_to_rad(deg)), - cos(deg_to_rad(deg))).rotated(rot)

func _wdir(deg: float) -> Vector2:     # a compass bearing as a unit vector in world metres (x east, y = z south)
	return Vector2(sin(deg_to_rad(deg)), - cos(deg_to_rad(deg)))

# how far in front of the tilted camera a point on the water is (metres); points behind it cannot be drawn
func _depth(w: Vector2) -> float:
	if not in3d(): return 1000.0
	var t: = cam3.global_transform
	return ( - t.basis.z).dot(Vector3(w.x - origin.x, 0.0, w.y - origin.y) - t.origin)

# a line on the water between two world points, cut off where it would pass behind the camera
func _wline(a: Vector2, b: Vector2, col: Color, width: float, dash: = 0.0) -> void :
	if in3d():
		var da: = _depth(a); var db: = _depth(b)
		if da < 2.0 and db < 2.0: return
		if da < 2.0: a = b.lerp(a, (db - 2.0) / (db - da))
		elif db < 2.0: b = a.lerp(b, (da - 2.0) / (da - db))
	var pa: = _p(a.x, a.y); var pb: = _p(b.x, b.y)
	if dash > 0.0: draw_dashed_line(pa, pb, col, width, dash)
	else: draw_line(pa, pb, col, width, true)

func _wpoly(w: PackedVector2Array, col: Color, width: float) -> void :
	var pts: = PackedVector2Array()
	for q in w:
		if _depth(q) < 2.0:
			if pts.size() > 1: draw_polyline(pts, col, width, true)
			pts = PackedVector2Array()
		else: pts.push_back(_p(q.x, q.y))
	if pts.size() > 1: draw_polyline(pts, col, width, true)

func tick(r: Dictionary) -> void :
	if game == null or not visible or size.x < 8: return
	race = r
	if follow and not r.is_empty(): cx = r.px;cz = r.pz
	var cover: = _cover()
	d = game.tactics(cx, cz, cover, WN)
	if d.is_empty(): return
	rot = ( - deg_to_rad(float(d.axis)) if wind_up else 0.0) + turn
	# the chart under it all: asked for again when the view has moved or zoomed enough
	var drift: = 1.0 if req_span <= 0.0 else Vector2(req_c.x - cx, req_c.y - cz).length() / span
	if req_span <= 0.0 or drift > 0.2 or absf(req_span - cover * 1.3) / req_span > 0.12:
		var g: = span * 0.1;req_c = Vector2(round(cx / g) * g, round(cz / g) * g);req_span = cover * 1.3
		var pre: Image = game.chart_request(3, req_c.x, req_c.y, req_span, 760)
		var hw: = req_span * 0.5;labels = game.map_labels(req_c.x - hw, req_c.y - hw, req_c.x + hw, req_c.y + hw, span)
		labels.sort_custom( func(a, b): return int(LABEL_ORDER.get(int(a.kind), 9)) < int(LABEL_ORDER.get(int(b.kind), 9)))   # (once, not every frame)
		if pre != null and tex == null: tex = ImageTexture.create_from_image(pre);tex_c = req_c;tex_span = req_span
	var img: Image = game.chart_work(3, 4.0)
	if img != null: tex = ImageTexture.create_from_image(img);tex_c = req_c;tex_span = req_span
	# tracks
	var t: float = d.time
	if t < last_time - 1.0: trails = [];trail_t = -1e9
	last_time = t
	var boats: Array = d.boats
	if trails.size() != boats.size():
		trails = []
		for i in boats.size(): trails.append(PackedVector2Array())
	if t - trail_t >= 2.0:
		trail_t = t
		for i in boats.size():
			var tr: PackedVector2Array = trails[i];tr.push_back(Vector2(boats[i].x, boats[i].z))
			if tr.size() > 500: tr = tr.slice(tr.size() - 400)
			trails[i] = tr
	queue_redraw()

# the ground the wind grid and the chart must cover: more of it when the view is tilted and looks out toward the horizon
func _cover() -> float:
	return span * maxf(size.x, size.y) / minf(size.x, size.y) * (1.5 + 2.2 * tilt_to)

func _txt(p: Vector2, s: String, sz: int, col: Color, align: = 0, is_bold: = false, backed: = false) -> void :
	var f: Font = T.bold if is_bold else T.font; var w: = f.get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, sz).x
	var x: = p.x - (w * 0.5 if align == 1 else (w if align == 2 else 0.0))
	if backed: draw_style_box(T.box(Color(0.04, 0.09, 0.13, 0.78), 5, Color(0, 0, 0, 0), 0, 0), Rect2(x - 6, p.y - sz * 0.75, w + 12, sz * 1.5))
	draw_string(f, Vector2(x, p.y + f.get_ascent(sz) * 0.42), s, HORIZONTAL_ALIGNMENT_LEFT, -1, sz, col)

func boat_col(i: int, q: Dictionary) -> Color:
	if q.me: return Color("f2c94c")
	var team: int = q.team
	if team >= 0: return Color("5aa9e6") if team == 0 else Color("e5786d")
	return Color(BOAT_COLS[i % BOAT_COLS.size()])

func _draw() -> void :
	if d.is_empty(): return
	var sc: = _sc()
	var v3: = in3d()
	bg.visible = tex != null and not v3
	if tex != null and not v3:
		var px: = tex_span * sc
		bg.texture = tex;bg.size = Vector2(px, px);bg.pivot_offset = Vector2(px, px) / 2;bg.rotation = rot;bg.position = _p(tex_c.x, tex_c.y) - Vector2(px, px) / 2
	_draw_wind(sc)
	_draw_labels()
	var twd: float = d.twd; var boats: Array = d.boats
	# dirty air: a cone of disturbed wind down from every sail
	var dn: = - _wdir(twd); var side: = Vector2( - dn.y, dn.x)
	for q in boats:
		if q.finished: continue
		var c: = Vector2(q.x, q.z); var L: float = maxf(float(q.loa) * 7.0, 45.0); var e1: = c + dn * L + side * L * 0.22; var e2: = c + dn * L - side * L * 0.22
		if _depth(c) < 2.0 or _depth(e1) < 2.0 or _depth(e2) < 2.0: continue
		draw_colored_polygon(PackedVector2Array([_p(c.x, c.y), _p(e1.x, e1.y), _p(e2.x, e2.y)]), Color(0.05, 0.1, 0.2, 0.1 if v3 else 0.16))
	# the course
	if race.has("lines"):
		var rt: PackedVector2Array = race.route
		for i in range(1, rt.size()): _wline(rt[i - 1], rt[i], Color(1, 1, 1, 0.3), 1.5, 9.0)
		var ln: PackedVector2Array = race.lines
		_wline(ln[0], ln[1], Color("d9661f"), 3.0);_txt((_p(ln[0].x, ln[0].y) + _p(ln[1].x, ln[1].y)) / 2 + Vector2(0, 14), "start", 12, Color("ffd9b8"), 1, true)
		_wline(ln[2], ln[3], Color("2f6fde"), 3.0);_txt((_p(ln[2].x, ln[2].y) + _p(ln[3].x, ln[3].y)) / 2 + Vector2(0, -14), "finish", 12, Color("cfe0ff"), 1, true)
		if race.has("laylines"):
			var lay: PackedVector2Array = race.laylines; var up: bool = d.get("up", true)
			for i in range(1, lay.size()):
				if (i <= 2) == up: _wline(lay[0], lay[i], Color(1, 1, 1, 0.75), 1.6, 7.0)
		if d.has("zone_r"):
			var zc: = Vector2(d.zone_x, d.zone_z); var zr: float = float(d.zone_r)
			if zr * sc > 6.0:
				for s in 32:
					if s % 2 == 0:
						var arc: = PackedVector2Array()
						for k in 5: arc.push_back(zc + Vector2.RIGHT.rotated(TAU * (s + k / 4.0) / 32.0) * zr)
						_wpoly(arc, Color(1, 1, 1, 0.85), 1.5)
		for m in race.marks:
			if v3: continue      # the real marks are there to see
			var mp: = _p(m.x, m.z); var big: bool = m.next
			draw_circle(mp, 8.0 if big else 6.0, Color("10202c"));draw_circle(mp, 6.0 if big else 4.5, m.color)
	# the ladder rung through your boat: square to the wind, so boats above it are ahead of you upwind (behind you downwind)
	var me: Dictionary = {}
	for q in boats:
		if q.me: me = q
	if not me.is_empty() and d.get("racing", false):
		var mc: = Vector2(me.x, me.z)
		_wline(mc - side * span * 4.0, mc + side * span * 4.0, Color(0.95, 0.75, 0.2, 0.55), 1.4, 12.0)
	# tracks, then boats
	for i in boats.size():
		var tr: PackedVector2Array = trails[i] if i < trails.size() else PackedVector2Array()
		if tr.size() > 1:
			var pts: = tr.slice(maxi(0, tr.size() - 160))
			pts.push_back(Vector2(boats[i].x, boats[i].z))
			_wpoly(pts, Color(boat_col(i, boats[i]), 0.75 if boats[i].me else 0.45), 2.4 if boats[i].me else 1.5)
	# who keeps clear, between you and the boats close to you
	if not me.is_empty():
		var prs: Array = d.pairs;prs.sort_custom( func(a, b): return float(a.dist) < float(b.dist))
		var pn: = 0
		for pr in prs.slice(0, 2):
			var o: Dictionary = boats[int(pr.i)]; var a: = _p(me.x, me.z); var b: = _p(o.x, o.z); var mine: bool = pr.mine
			var col: = Color("d0262b") if mine else Color("1f9d4c")
			_wline(Vector2(me.x, me.z), Vector2(o.x, o.z), Color(col, 0.8), 2.0)
			var rule: String = String(pr.rule); var cut: = rule.find(" - ")
			pn += 1
			var ly: = minf(a.y, b.y) - 30.0
			if v3: ly = minf(_p(me.x, me.z, float(me.loa) * 1.45).y, _p(o.x, o.z, float(o.loa) * 1.45).y) - 36.0   # clear of the mast-top names
			_txt(Vector2(a.x, ly - pn * 24.0), ("Keep clear: " if mine else "Your right of way: ") + (rule.substr(cut + 3) if cut >= 0 else rule) + ("  (%s)" % rule.substr(0, cut) if cut >= 0 else ""), 13, Color.WHITE, 1, true, true)
	placed = []
	if not me.is_empty(): placed.append(_p(me.x, me.z) - Vector2(0, maxf(float(me.loa) * sc, 22.0) * 0.5 + 12))
	for i in boats.size():
		if not boats[i].me:
			if v3: _tag(boats[i], boat_col(i, boats[i]))
			else: _boat(boats[i], boat_col(i, boats[i]), sc, twd)
	if not me.is_empty():
		if v3: _tag(me, boat_col(0, me))
		else: _boat(me, boat_col(0, me), sc, twd)
	# lifted or headed, said beside your boat
	if d.has("cue") and not me.is_empty():
		# a rules situation: what you are asked to do, in words, at the top of the water
		var cue: String = d.cue; var f: Font = T.bold; var wmax: = minf(size.x * 0.5, 760.0)
		var lines: = [""]
		for word in cue.split(" "):
			var cand: String = (lines[-1] + " " + word).strip_edges()
			if f.get_string_size(cand, HORIZONTAL_ALIGNMENT_LEFT, -1, 16).x > wmax and lines[-1] != "": lines.append(word)
			else: lines[-1] = cand
		for k in lines.size(): _txt(Vector2(size.x / 2, top_inset + 46 + k * 26), lines[k], 16, Color("ffe9a8"), 1, true, true)
	elif not me.is_empty() and d.has("fav") and not me.finished:
		var m: float = d.fav; var up2: bool = d.up; var turn: = "tack" if up2 else "gybe"; var lay: int = d.get("lay", 0); var s: String
		if d.has("fav_text"): s = d.fav_text
		elif lay > 0: s = "Laying the mark"
		elif lay < 0: s = "On the layline: %s for the mark" % turn
		elif absf(m) < 4.0: s = "Wind near its average"
		elif up2: s = ("Lifted %d deg" % int(round(m))) if m > 0.0 else ("Headed %d deg - tack" % int(round( - m)))
		else: s = ("Headed %d deg - good gybe" % int(round(m))) if m > 0.0 else ("Lifted %d deg - gybe" % int(round( - m)))
		_txt(_p(me.x, me.z) + Vector2(0, maxf(float(me.loa) * sc, 22.0) * 0.5 + 34), s, 14, T.GOOD if m >= 4.0 else (T.WARN if m > -4.0 else Color("ff8d85")), 1, true, true)
	_wind_rose()
	_draw_tools()

func _draw_wind(sc: float) -> void :
	var w: PackedFloat32Array = d.wind; var n: int = d.wind_n; var mean: float = maxf(float(d.wind_mean), 0.5)
	var cover: = _cover(); var v3: = in3d(); var wp: = PackedVector2Array();wp.resize(n * n); var ok: = PackedByteArray();ok.resize(n * n)
	# more wind: darker, ruffled water; less: paler. One colour per grid point, blended across each cell.
	var pts: = PackedVector2Array(); var cols: = PackedColorArray()
	pts.resize(n * n);cols.resize(n * n)
	for j in n:
		for i in n:
			var wq: = Vector2(float(d.get("wind_x", cx)) + (i / (n - 1.0) - 0.5) * cover, float(d.get("wind_z", cz)) + (j / (n - 1.0) - 0.5) * cover)
			wp[j * n + i] = wq;ok[j * n + i] = 1 if _depth(wq) > 2.0 else 0
			pts[j * n + i] = _p(wq.x, wq.y) if ok[j * n + i] else Vector2.ZERO
			var kn0: = w[(j * n + i) * 2 + 1]
			var k: = clampf(kn0 / mean - 1.0, -0.5, 0.6)
			cols[j * n + i] = Color(0.85, 0.94, 1.0, 0.0) if kn0 < 0.0 else (Color(0.02, 0.10, 0.24, k * 0.75) if k > 0.0 else Color(0.85, 0.94, 1.0, - k * 0.6))
	for j in n - 1:
		for i in n - 1:
			var a: = j * n + i
			if ok[a] + ok[a + 1] + ok[a + n] + ok[a + n + 1] < 4: continue
			if maxf(maxf(pts[a].x, pts[a + 1].x), maxf(pts[a + n].x, pts[a + n + 1].x)) < 0.0 or minf(minf(pts[a].x, pts[a + 1].x), minf(pts[a + n].x, pts[a + n + 1].x)) > size.x: continue
			if maxf(maxf(pts[a].y, pts[a + 1].y), maxf(pts[a + n].y, pts[a + n + 1].y)) < 0.0 or minf(minf(pts[a].y, pts[a + 1].y), minf(pts[a + n].y, pts[a + n + 1].y)) > size.y: continue
			draw_polygon(PackedVector2Array([pts[a], pts[a + 1], pts[a + n + 1], pts[a + n]]), PackedColorArray([cols[a], cols[a + 1], cols[a + n + 1], cols[a + n]]))
	for j in range(0, n, 2):
		for i in range(0, n, 2):
			var c: = pts[j * n + i]
			if ok[j * n + i] == 0 or c.x < 0 or c.y < top_inset or c.x > size.x or c.y > size.y: continue
			var kn: = w[(j * n + i) * 2 + 1]; var L: = clampf(8.0 + kn * 1.3, 10.0, 34.0); var col: = Color(1, 1, 1, 0.6)
			if kn < 0.0: continue
			# the arrow lies on the water: its two ends are world points, so it foreshortens with the tilt
			var half: = - _wdir(w[(j * n + i) * 2]) * L * 0.5 / sc; var wa: = wp[j * n + i] - half; var wb: = wp[j * n + i] + half
			if _depth(wa) < 2.0 or _depth(wb) < 2.0: continue
			var a: = _p(wa.x, wa.y); var b: = _p(wb.x, wb.y)
			if a.distance_to(b) < 3.0: continue
			var blow: = (b - a).normalized(); var pp: = Vector2( - blow.y, blow.x)
			draw_line(a, b, col, 1.6, true);draw_colored_polygon(PackedVector2Array([b + blow * 5, b + pp * 3.5, b - pp * 3.5]), col)

func _boat(q: Dictionary, col: Color, sc: float, twd: float) -> void :
	var c: = _p(q.x, q.z); var L: float = maxf(float(q.loa) * sc, 22.0 if q.me else 17.0)
	var f: = Vector2(sin(float(q.psi)), - cos(float(q.psi))).rotated(rot); var r: = Vector2( - f.y, f.x)
	var bw: float = clampf(float(q.beam) / float(q.loa), 0.2, 0.42) * 0.5
	var hull: = PackedVector2Array()
	for sgn in [1.0, -1.0]:
		for i in 9:
			var j: int = i if sgn > 0 else 8 - i; var y: = -0.5 + j / 8.0
			var w: = bw * sqrt(clampf((0.5 - y) / 0.55, 0.0, 1.0)) * (0.8 + 0.2 * clampf((y + 0.5) / 0.3, 0.0, 1.0))
			hull.push_back(c + f * y * L + r * sgn * w * L)
	if q.finished: col = Color(col, 0.45)
	draw_colored_polygon(hull, col);draw_polyline(hull, Color("10202c"), 1.5, true)
	# the sail, on the side away from the wind, at the angle the boom really is
	var tack: int = q.tack; var out: float = clampf(float(q.boom), 0.12, 1.5) * (1.0 if tack > 0 else -1.0)
	var mast: = c + f * 0.14 * L; var boom: = ( - f).rotated(out)
	# your own sail shows its trim: green drawing well, amber luffing (sheet in or bear away), red stalled (ease or head up)
	var sail_col: = Color("fbfcfd")
	if q.me: sail_col = [Color("4ccf7a"), Color("f5b041"), Color("e5484d")][clampi(int(q.get("trim", 0)), 0, 2)]
	draw_polyline(PackedVector2Array([mast, mast + boom * 0.27 * L + r * ( - 0.05 if tack > 0 else 0.05) * L, mast + boom * 0.5 * L]), sail_col, maxf(2.5, L * 0.09), true)
	if q.kite: draw_arc(c + f * 0.62 * L, L * 0.22, f.angle() - 1.2, f.angle() + 1.2, 8, Color("e5484d"), maxf(2.0, L * 0.07), true)
	# port tack red, starboard tack green: the dot on the bow says which rule-10 side this boat is on
	draw_circle(c + f * 0.5 * L, maxf(3.0, L * 0.09), Color("1f9d4c") if tack > 0 else Color("d0262b"))
	if q.penalty: draw_arc(c, L * 0.7, 0, TAU, 20, Color("f2c94c"), 2.0, true)
	var lab: String = "You" if q.me else String(q.sail)
	var lp: = c - Vector2(0, L * 0.5 + 12); var free: bool = q.me
	if not q.me and span < 2500.0:
		free = true
		for o in placed:
			if absf(o.x - lp.x) < 64.0 and absf(o.y - lp.y) < 14.0: free = false;break
		if free: placed.append(lp)
	if free: _txt(c - Vector2(0, L * 0.5 + 12), lab + ("  %.1f kn" % float(q.kn) if q.me or span < 500.0 else ""), 12, Color.WHITE if q.me else Color(1, 1, 1, 0.85), 1, true)

# Tilted view: the boat itself is the 3D model; here only its name over the mast and the port/starboard dot at the bow
func _tag(q: Dictionary, col: Color) -> void :
	var w: = Vector2(q.x, q.z)
	if _depth(w) < 2.0: return
	var f: = Vector2(sin(float(q.psi)), - cos(float(q.psi))); var bow: = w + f * float(q.loa) * 0.5
	var tack: int = q.tack
	draw_circle(_p(bow.x, bow.y, 0.6), 4.0, Color("1f9d4c") if tack > 0 else Color("d0262b"))
	if q.penalty: draw_arc(_p(w.x, w.y), 16.0, 0, TAU, 20, Color("f2c94c"), 2.0, true)
	var top: = _p(w.x, w.y, float(q.loa) * 1.45) - Vector2(0, 10)
	var lab: String = "You" if q.me else String(q.sail)
	_txt(top, lab + ("  %.1f kn" % float(q.kn) if q.me or span < 500.0 else ""), 12, col.lightened(0.5), 1, true, true)

# Place names on the map. Towns first, then venues, waters, islands, clubs and lights; a name is left out where it
# would sit on one already placed.
const LABEL_ORDER: = {3: 0, 0: 1, 4: 2, 5: 3, 1: 4, 2: 5}
func _draw_labels() -> void :
	if labels.is_empty(): return
	var order: = labels
	var put: Array[Rect2] = []; var seen: = {}
	for q in order:
		var kind: int = q.kind; var name_: String = q.name
		if seen.has(name_) or ((kind == 1 or kind == 2) and span > 3500.0) or (kind == 5 and span > 30000.0): continue
		var w: = Vector2(q.x, q.z)
		if _depth(w) < 2.0: continue
		var p: = _p(w.x, w.y)
		if p.x < -40.0 or p.y < top_inset + 34.0 or p.x > size.x + 40.0 or p.y > size.y + 20.0: continue
		var sz: = 16 if kind == 3 else (14 if kind == 4 or kind == 0 else 12)
		var f: Font = T.bold if kind == 3 or kind == 0 or kind == 4 else T.font
		var tw: = f.get_string_size(name_, HORIZONTAL_ALIGNMENT_LEFT, -1, sz).x
		var at: = Vector2(p.x - tw * 0.5, p.y + sz * 0.35) if kind == 4 else Vector2(p.x + 8.0, p.y + sz * 0.35)
		var box: = Rect2(at.x - 6.0, at.y - sz, tw + 12.0, sz * 1.4)
		var clash: = false
		for o in put:
			if o.intersects(box): clash = true;break
		if clash: continue
		put.append(box);seen[name_] = true
		var ink: = Color("1b3d5c") if kind == 4 else (Color("2a2118") if kind == 3 else (Color("7a1f6e") if kind == 2 else Color("3a3126")))
		var halo: = Color(0.85, 0.93, 0.98, 0.85) if kind == 4 else Color(1, 1, 1, 0.85)
		match kind:
			3: draw_circle(p, 4.5, Color("2a2118"));draw_circle(p, 2.5, Color.WHITE)
			0: draw_rect(Rect2(p - Vector2(4, 4), Vector2(8, 8)), Color("c2410c"));draw_rect(Rect2(p - Vector2(2, 2), Vector2(4, 4)), Color.WHITE)
			1: draw_colored_polygon(PackedVector2Array([p + Vector2(0, -5), p + Vector2(4.5, 4), p + Vector2(-4.5, 4)]), Color("1d4ed8"))
			2: draw_circle(p, 4.0, Color("a21caf"));draw_circle(p, 1.6, Color("fde68a"))
			5: draw_circle(p, 2.5, Color("3a3126"))
		draw_string_outline(f, at, name_, HORIZONTAL_ALIGNMENT_LEFT, -1, sz, 5, halo)
		draw_string(f, at, name_, HORIZONTAL_ALIGNMENT_LEFT, -1, sz, ink)

# a scale bar (flat view only: tilted, a metre is a different length up the screen) and the zoom buttons
func _draw_tools() -> void :
	buttons = []
	var o: = Vector2(28, top_inset + 196)
	for k in 2:
		var r: = Rect2(o + Vector2(k * 46, 0), Vector2(40, 40))
		draw_style_box(T.box(Color(0.04, 0.09, 0.13, 0.85), 8, Color(1, 1, 1, 0.35), 1, 0), r)
		var c: = r.get_center()
		draw_line(c - Vector2(9, 0), c + Vector2(9, 0), Color.WHITE, 3.0)
		if k == 0: draw_line(c - Vector2(0, 9), c + Vector2(0, 9), Color.WHITE, 3.0)
		buttons.append([r, "in" if k == 0 else "out"])
	_txt(o + Vector2(43, 54), "zoom", 11, Color(1, 1, 1, 0.75), 1)
	if in3d(): return
	var m: = 130.0 / _sc(); var p10: = pow(10.0, floor(log(m) / log(10.0))); var n: = m / p10
	var len_m: = p10 * (5.0 if n >= 5.0 else (2.0 if n >= 2.0 else 1.0)); var px: = len_m * _sc()
	var a: = Vector2(size.x / 2 - px / 2, size.y - 44.0)
	draw_line(a + Vector2(0, 1), a + Vector2(px, 1), Color(0, 0, 0, 0.5), 5.0);draw_line(a, a + Vector2(px, 0), Color.WHITE, 3.0)
	for e in [a, a + Vector2(px, 0)]: draw_line(e - Vector2(0, 6), e + Vector2(0, 6), Color.WHITE, 3.0)
	_txt(a + Vector2(px / 2, -13), ("%d m" % int(len_m)) if len_m < 1000.0 else ("%s km" % str(len_m / 1000.0).trim_suffix(".0")), 12, Color.WHITE, 1, true, true)

# a click on one of the on-screen buttons? (true: it was used)
func click(pos: Vector2) -> bool:
	for b in buttons:
		if (b[0] as Rect2).has_point(pos): zoom(-0.35 if b[1] == "in" else 0.35);return true
	return false

func _wind_rose() -> void :
	var o: = Vector2(70, top_inset + 86); var twd: float = d.twd; var axis: float = d.axis
	draw_circle(o, 50, Color(0.04, 0.09, 0.13, 0.82))
	var blow: = - _dir(twd); var ax: = - _dir(axis)
	draw_line(o - ax * 40, o + ax * 40, Color(1, 1, 1, 0.22), 2.0, true)       # where the wind was when the course was laid
	draw_line(o - blow * 34, o + blow * 22, T.ACC, 4.0, true)
	var hd: = o + blow * 36; var pp: = Vector2( - blow.y, blow.x)
	draw_colored_polygon(PackedVector2Array([hd, hd - blow * 15 + pp * 9, hd - blow * 15 - pp * 9]), T.ACC)
	var sh: = wrapf(twd - axis, -180.0, 180.0)
	_txt(o + Vector2(0, 66), "WIND %03d  %.0f kn" % [int(round(twd)) % 360, float(d.tws)], 13, T.TXT, 1, true, true)
	if d.get("racing", false):
		_txt(o + Vector2(0, 90), "steady" if absf(sh) < 2.5 else ("%d deg %s of the course" % [int(round(absf(sh))), "right" if sh > 0 else "left"]), 12, T.ACC if absf(sh) >= 2.5 else T.DIM, 1, false, true)
	_txt(Vector2(size.x / 2, top_inset + 16), "Tactics view  -  wheel: tilt  -  + and - (or Ctrl+wheel): zoom  -  drag: pan  -  right-drag: tilt and turn%s  -  C: %s  -  H: follow  -  F2: full 3D" % ["  -  Home: flat" if tilt_to > 0.0 or turn != 0.0 else "", "north up" if wind_up else "wind up"], 11, Color(1, 1, 1, 0.8), 1)
