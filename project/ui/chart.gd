extends Control




const T: = preload("res://ui/theme.gd")
const Controls: = preload("res://ui/controls.gd")
signal enlarge_requested
signal review_closed

var game: Object
var mode: = "mini"
var slot: = 0
var follow: = true
var cx: = 0.0
var cz: = 0.0
var span: = 6000.0
var show_lay: = true
var race: = {}
var over: = {}
var over_key: = ""
var tex: ImageTexture
var tex_c: = Vector2.ZERO
var tex_span: = 0.0
var req_c: = Vector2.ZERO
var req_span: = 0.0
var have_final: = false
var dragging: = false
var budget: = -1.0
var marker: = Vector2.INF
var route: = PackedVector2Array()
# Race review: the recorded tracks (LfxGame.review()), the race time shown and the playback controls
var review: = {}
var review_t: = 0.0
var playing: = false
var rate: = 30.0
var bar: PanelContainer
var play_btn: Button
var rate_btn: Button
var scrub: HSlider
var clock_lbl: Label
const RATES: = [8.0, 30.0, 120.0]
const INK: = Color("1b2b3a")
const FILL: = [Color8(126, 182, 222), Color8(154, 201, 234), Color8(186, 220, 242), Color8(214, 235, 248), Color8(236, 245, 251), Color8(250, 252, 253)]

func _ready() -> void :
	clip_contents = true;mouse_filter = Control.MOUSE_FILTER_STOP if mode != "preview" else Control.MOUSE_FILTER_IGNORE
	focus_mode = Control.FOCUS_NONE

func _rv_end() -> float:
	return float(review.rc0) + (int(review.n) - 1) * float(review.dt)

func begin_review(r: Dictionary) -> bool:
	if int(r.get("n", 0)) < 2: return false
	review = r;follow = false;playing = false;review_t = _rv_end()
	var lo: = Vector2(1e18, 1e18); var hi: = Vector2(-1e18, -1e18)
	for b in r.boats:
		var xs: PackedFloat32Array = b.x; var zs: PackedFloat32Array = b.z
		for k in range(0, xs.size(), 4): lo = lo.min(Vector2(xs[k], zs[k]));hi = hi.max(Vector2(xs[k], zs[k]))
	cx = (lo.x + hi.x) / 2;cz = (lo.y + hi.y) / 2
	span = clampf(maxf((hi.x - lo.x) * minf(size.x, size.y) / maxf(size.x, 8.0), hi.y - lo.y) * 1.35 + 200.0, 600, 300000)
	if bar == null: _build_bar()
	scrub.min_value = float(r.rc0);scrub.max_value = _rv_end();scrub.step = 0.0;review_t = _rv_end();scrub.set_value_no_signal(review_t)
	bar.visible = true;_place_bar();_bar_text();play_btn.grab_focus.call_deferred();set_process(true);queue_redraw()
	return true

func end_review() -> void :
	review = {};playing = false
	if bar: bar.visible = false
	set_process(false)

func _build_bar() -> void :
	bar = PanelContainer.new();bar.add_theme_stylebox_override("panel", T.box(Color(0.04, 0.09, 0.13, 0.92), 8, T.LINE, 1, 8));add_child(bar)
	var h: = HBoxContainer.new();h.add_theme_constant_override("separation", 10);bar.add_child(h)
	play_btn = Button.new();play_btn.custom_minimum_size = Vector2(84, 36);play_btn.pressed.connect(_toggle_play);h.add_child(play_btn)
	clock_lbl = T.label("", 15, T.TXT, true);clock_lbl.custom_minimum_size = Vector2(128, 0);clock_lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER;h.add_child(clock_lbl)
	scrub = HSlider.new();scrub.size_flags_horizontal = Control.SIZE_EXPAND_FILL;scrub.size_flags_vertical = Control.SIZE_SHRINK_CENTER;scrub.custom_minimum_size = Vector2(120, 24)
	scrub.value_changed.connect( func(v: float): review_t = v;_bar_text();queue_redraw());h.add_child(scrub)
	rate_btn = Button.new();rate_btn.custom_minimum_size = Vector2(70, 36);rate_btn.tooltip_text = "Playback speed";h.add_child(rate_btn)
	rate_btn.pressed.connect( func(): rate = RATES[(RATES.find(rate) + 1) % RATES.size()];_bar_text())
	var cb: = Button.new();cb.text = "Results";cb.custom_minimum_size = Vector2(96, 36);cb.pressed.connect( func(): review_closed.emit());h.add_child(cb)

func _toggle_play() -> void :
	if not playing and review_t >= _rv_end() - 0.5: review_t = float(review.rc0)
	playing = not playing;_bar_text()

func _clock(t: float) -> String:
	var a: = int(absf(t));return ("-" if t < 0.0 else "") + ("%d:%02d:%02d" % [a / 3600, (a / 60) % 60, a % 60] if a >= 3600 else "%d:%02d" % [a / 60, a % 60])

func _bar_text() -> void :
	play_btn.text = "Pause" if playing else "Play";rate_btn.text = "%dx" % int(rate)
	clock_lbl.text = "%s / %s" % [_clock(review_t), _clock(_rv_end())]

func _place_bar() -> void :
	if bar == null: return
	var x0: = 366.0; var x1: = size.x - 150.0
	if x1 - x0 < 480.0: x0 = 14.0;x1 = size.x - 14.0;bar.position = Vector2(x0, size.y - 160.0)
	else: bar.position = Vector2(x0, size.y - 66.0)
	bar.size = Vector2(x1 - x0, 52.0)

func _notification(what: int) -> void :
	if what == NOTIFICATION_RESIZED: _place_bar()

func _process(dt: float) -> void :
	if review.is_empty() or not playing: return
	review_t += dt * rate
	if review_t >= _rv_end(): review_t = _rv_end();playing = false
	scrub.set_value_no_signal(review_t);_bar_text();queue_redraw()

# One boat's recorded position and heading at the review time
func _rv_at(b: Dictionary, t: float) -> Array:
	var xs: PackedFloat32Array = b.x; var zs: PackedFloat32Array = b.z; var ps: PackedFloat32Array = b.psi
	var f: = clampf((t - float(review.rc0)) / float(review.dt), 0.0, float(xs.size() - 1)); var i: = mini(int(f), xs.size() - 2); var u: = f - i
	return [lerpf(xs[i], xs[i + 1], u), lerpf(zs[i], zs[i + 1], u), lerp_angle(ps[i], ps[i + 1], u), f]

func _draw_review(sc: float) -> void :
	var boats: Array = review.boats; var k: = 0; var placed: Array[Vector2] = []
	for pass_me in 2:
		k = 0
		for b in boats:
			k += 1
			var me: bool = b.me
			if me != (pass_me == 1): continue
			var team: int = b.team
			var col: Color = T.BAD if me else ((Color("2f6fde") if team == 0 else Color("b0306a")) if team >= 0 else Color.from_hsv(fmod(0.55 + k * 0.618, 1.0), 0.55, 0.5))
			var at: = _rv_at(b, review_t); var xs: PackedFloat32Array = b.x; var zs: PackedFloat32Array = b.z
			var last: = int(at[3]); var stride: = maxi(1, last / 500); var pts: = PackedVector2Array()
			for i in range(0, last + 1, stride): pts.push_back(_p(xs[i], zs[i]))
			var c: = _p(at[0], at[1]);pts.push_back(c)
			if pts.size() > 1: draw_polyline(pts, Color(col, 0.9 if me else 0.55), 2.6 if me else 1.4, true)
			var s: float = maxf(7.0 if me else 5.5, float(b.loa) * sc); var psi: float = at[2]
			var f: = Vector2(sin(psi), - cos(psi)); var rgt: = Vector2( - f.y, f.x)
			draw_colored_polygon(PackedVector2Array([c + f * s * 0.6, c - f * s * 0.45 + rgt * s * 0.3, c - f * s * 0.45 - rgt * s * 0.3]), col)
			var clear: = true
			for q in placed:
				if absf(q.x - c.x) < 62.0 and absf(q.y - c.y) < 13.0: clear = false;break
			if me or clear: placed.push_back(c);_txt(c + Vector2(7, -16), "You" if me else String(b.sail), 12, col, 0, true)

# your tacks and gybes so far, as marks on your track: green a good call on the wind (a header, or the layline), grey
# about even, red one that gave away a lift; small and pale at the marks, where the course decides
const TURN_COLS: = [Color("1f9d4c"), Color("1f9d4c"), Color("8a8f94"), Color("d0262b"), Color(0.4, 0.4, 0.4, 0.5)]
const TURN_TAGS: = ["shift", "layline", "even", "lift lost", ""]
func _draw_turns() -> void :
	var tv: Array = review.get("turns", [])
	if tv.is_empty(): return
	for e in tv:
		if float(e.rc) > review_t: continue
		var p: = _p(e.x, e.z); var k: int = e.kind; var c: Color = TURN_COLS[k]
		var r: = 4.0 if k == 4 else 6.5
		draw_circle(p, r + 1.5, Color(1, 1, 1, 0.9) if k != 4 else Color(1, 1, 1, 0.4));draw_circle(p, r, c)
		if k != 4 and span < 6000.0: _txt(p + Vector2(9, -7), TURN_TAGS[k], 11, c.darkened(0.25), 0, true)
	var o: = Vector2(14, 44)
	draw_style_box(T.box(Color(1, 1, 1, 0.85), 6, Color(0, 0, 0, 0.2), 1, 0), Rect2(o, Vector2(300, 52)))
	_txt(o + Vector2(10, 6), "Your tacks and gybes:", 12, Color("1b2a36"), 0, true)
	var x: = 10.0
	for k in [0, 2, 3]:
		draw_circle(o + Vector2(x + 6, 36), 5.5, TURN_COLS[k]);_txt(o + Vector2(x + 15, 29), ["good call", "even", "gave away a lift"][[0, 2, 3].find(k)], 12, Color("1b2a36"))
		x += 92.0 if k != 2 else 62.0

func reset_view(distance_race: bool) -> void :
	follow = true;span = 60000.0 if distance_race else 9000.0

func _scale() -> float:
	return minf(size.x, size.y) / span

func _p(wx: float, wz: float) -> Vector2:
	var sc: = _scale();return Vector2(size.x / 2 + (wx - cx) * sc, size.y / 2 + (wz - cz) * sc)

func _gui_input(ev: InputEvent) -> void :
	if mode == "mini":
		if ev is InputEventMouseButton and ev.pressed and ev.button_index == MOUSE_BUTTON_LEFT: enlarge_requested.emit();accept_event()
		return
	if ev is InputEventMouseButton:
		if ev.button_index == MOUSE_BUTTON_WHEEL_UP and ev.pressed: span = clampf(span * exp(-0.18), 600, 300000);accept_event()
		elif ev.button_index == MOUSE_BUTTON_WHEEL_DOWN and ev.pressed: span = clampf(span * exp(0.18), 600, 300000);accept_event()
		elif ev.button_index == MOUSE_BUTTON_LEFT: dragging = ev.pressed;accept_event()
	elif ev is InputEventMouseMotion:
		if dragging: cx -= ev.relative.x / _scale();cz -= ev.relative.y / _scale();follow = false
		queue_redraw()

func pan(v: Vector2, dt: float) -> void :
	if v.length() > 0.15: cx += v.x * span * 0.6 * dt;cz += v.y * span * 0.6 * dt;follow = false

func zoom(d: float) -> void :
	span = clampf(span * exp(d), 600, 300000)


func tick(r: Dictionary) -> void :
	if game == null or not visible or size.x < 8: return
	race = r
	if mode != "preview" and not r.is_empty():
		if mode == "mini":
			var typ: String = r.type
			cx = r.px;cz = r.pz;span = float(r.length) * 2.3 if typ == "buoy" else (9000.0 if typ == "distance" else 6000.0)
		elif follow: cx = r.px;cz = r.pz
	var aspect: = maxf(size.x, size.y) / minf(size.x, size.y); var rspan: = span * maxf(1.3, aspect * 1.12)
	var res: = 170 if mode != "big" else int(minf(900.0, minf(size.x, size.y) * 0.8 * rspan / span))
	var drift: = 1.0 if req_span <= 0.0 else Vector2(req_c.x - cx, req_c.y - cz).length() / span
	if req_span <= 0.0 or drift > 0.12 or absf(req_span - rspan) / span > 0.05:
		var g: = span * 0.1;req_c = Vector2(round(cx / g) * g, round(cz / g) * g);req_span = rspan
		var pre: Image = game.chart_request(slot, req_c.x, req_c.y, rspan, res)
		if pre != null and (tex == null or not _covers()):
			tex = ImageTexture.create_from_image(pre);tex_c = req_c;tex_span = rspan
	var img: Image = game.chart_work(slot, budget if budget > 0.0 else (10.0 if mode == "big" else 3.0))
	if img != null: tex = ImageTexture.create_from_image(img);tex_c = req_c;tex_span = req_span

	var hw: = size.x / 2 / _scale(); var hh: = size.y / 2 / _scale()
	var key: = "%d:%d:%d" % [int(cx / (span * 0.15)), int(cz / (span * 0.15)), int(span / 50.0)]
	if key != over_key:
		over_key = key;over = game.chart_overlays(cx - hw * 1.4, cz - hh * 1.4, cx + hw * 1.4, cz + hh * 1.4, span)
	queue_redraw()

func _covers() -> bool:
	return tex_span > 0.0 and absf(tex_c.x - cx) + span / 2 < tex_span / 2 and absf(tex_c.y - cz) + span / 2 < tex_span / 2 and tex_span < span * 4

func _txt(p: Vector2, s: String, sz: int, col: Color, align: = 0, is_bold: = false) -> void :
	var f: Font = T.bold if is_bold else T.font; var w: = f.get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, sz).x
	draw_string(f, Vector2(p.x - (w * 0.5 if align == 1 else (w if align == 2 else 0.0)), p.y + f.get_ascent(sz)), s, HORIZONTAL_ALIGNMENT_LEFT, -1, sz, col)

func _aid_col(c: int) -> Color:
	match c:
		1: return Color.WHITE
		2: return Color("111111")
		3: return Color("d4202a")
		4: return Color("1a8a3a")
		6: return Color("e8c21a")
		11: return Color("e07b1a")
	return Color("7a3fa0")

func _draw() -> void :
	var sc: = _scale()
	draw_rect(Rect2(Vector2.ZERO, size), Color("f0e3be"))
	if tex != null:
		var o: = _p(tex_c.x - tex_span / 2, tex_c.y - tex_span / 2);draw_texture_rect(tex, Rect2(o, Vector2(tex_span * sc, tex_span * sc)), false)

	if over.has("soundings"):
		# (soundings are picked for the big chart: on a small one they would sit on top of each other, so each keeps its distance)
		var gap: = 44.0 if mode == "mini" else 30.0; var put: Array[Vector2] = []
		for s in over.soundings:
			var sp: = _p(s.x, s.z); var free: = sp.x > -20.0 and sp.y > (26.0 if mode == "mini" else -20.0) and sp.x < size.x + 20.0 and sp.y < size.y + 20.0
			if free:
				for q in put:
					if absf(q.x - sp.x) < gap and absf(q.y - sp.y) < gap * 0.6: free = false;break
			if not free: continue
			put.push_back(sp)
			_txt(_p(s.x, s.z) - Vector2(0, 7), ("%.1f" % s.y) if s.y < 10.0 else ("%.0f" % s.y), 12, Color(0.12, 0.18, 0.24, 0.8), 1)
		var hc: = Color("3a2a5a")
		for hz in over.hazards:
			var p: = _p(hz.x, hz.z); var r: = 4.0
			match int(hz.type):
				0: draw_line(p - Vector2(r * 1.5, 0), p + Vector2(r * 1.5, 0), hc, 1.3);draw_line(p - Vector2(0, r), p + Vector2(0, r), hc, 1.3)
				1: draw_line(p - Vector2(r, r), p + Vector2(r, r), hc, 1.3);draw_line(p + Vector2(r, - r), p + Vector2( - r, r), hc, 1.3);draw_line(p - Vector2(r, 0), p + Vector2(r, 0), hc, 1.3)
				_: draw_arc(p, r * 1.3, 0, TAU, 12, hc, 1.3)
		for a in over.aids:
			var p: = _p(a.x, a.z); var r: = 5.0 if span < 8000 else 3.2
			if a.light: draw_colored_polygon(PackedVector2Array([p, p + Vector2(r * 1.2, r * 2.0), p + Vector2(r * 2.1, r * 0.9)]), Color(0.78, 0.16, 0.67, 0.6));continue
			var c: = _aid_col(int(a.colour)); var ol: = Color("222222")
			if a.beacon: draw_rect(Rect2(p.x - r * 0.6 - 1, p.y - r * 1.6 - 1, r * 1.2 + 2, r * 1.6 + 2), ol);draw_rect(Rect2(p.x - r * 0.6, p.y - r * 1.6, r * 1.2, r * 1.6), c)
			elif int(a.shape) == 1: draw_rect(Rect2(p.x - r * 0.7 - 1, p.y - r * 1.4 - 1, r * 1.4 + 2, r * 1.4 + 2), ol);draw_rect(Rect2(p.x - r * 0.7, p.y - r * 1.4, r * 1.4, r * 1.4), c)
			elif int(a.shape) == 2:
				draw_colored_polygon(PackedVector2Array([p + Vector2( - r - 1, 1), p + Vector2(r + 1, 1), p + Vector2(0, - r * 1.6 - 2)]), ol)
				draw_colored_polygon(PackedVector2Array([p + Vector2( - r * 0.8, 0), p + Vector2(r * 0.8, 0), p + Vector2(0, - r * 1.6)]), c)
			else: draw_circle(p - Vector2(0, r * 0.6), r * 0.8 + 1, ol);draw_circle(p - Vector2(0, r * 0.6), r * 0.8, c)
			if span < 4000 and String(a.name) != "": _txt(p + Vector2(r + 4, - r - 9), a.name, 12, Color("4a2a5a"))

	if route.size() > 1:
		for i in range(1, route.size()): draw_dashed_line(_p(route[i - 1].x, route[i - 1].y), _p(route[i].x, route[i].y), Color(0.12, 0.24, 0.35, 0.7), 2.0, 8.0)
	if marker != Vector2.INF:
		var m: = _p(marker.x, marker.y);draw_circle(m, 8, Color.WHITE);draw_circle(m, 5.5, T.BAD)

	if race.has("lines"):
		var rt: PackedVector2Array = race.route
		for i in range(1, rt.size()): draw_dashed_line(_p(rt[i - 1].x, rt[i - 1].y), _p(rt[i].x, rt[i].y), Color(0.12, 0.24, 0.35, 0.5), 1.8, 7.0)
		var ln: PackedVector2Array = race.lines
		draw_line(_p(ln[0].x, ln[0].y), _p(ln[1].x, ln[1].y), Color("d97a1f"), 2.5, true);draw_line(_p(ln[2].x, ln[2].y), _p(ln[3].x, ln[3].y), Color("2f6fde"), 2.5, true)
		if show_lay and race.has("laylines") and review.is_empty():
			var lay: PackedVector2Array = race.laylines
			for i in range(1, lay.size()): draw_dashed_line(_p(lay[0].x, lay[0].y), _p(lay[i].x, lay[i].y), Color(0.12, 0.12, 0.12, 0.45), 1.2, 5.0)
		for m in race.marks:
			var p: = _p(m.x, m.z)
			if m.next and review.is_empty(): draw_circle(p, 8, Color("111111"))
			draw_circle(p, 6.0 if m.next and review.is_empty() else 4.3, m.color)
	if not review.is_empty(): _draw_review(sc);_draw_turns()
	if race.has("boats"):
		for o in (race.boats if review.is_empty() else []):
			var s: float = maxf(5.0, float(o.loa) * sc); var psi: float = o.psi; var c: = _p(o.x, o.z)
			var f: = Vector2(sin(psi), - cos(psi)); var rgt: = Vector2( - f.y, f.x)
			draw_colored_polygon(PackedVector2Array([c + f * s * 0.6, c - f * s * 0.45 + rgt * s * 0.3, c - f * s * 0.45 - rgt * s * 0.3]), T.BAD if o.me else (T.WARN if o.penalty else Color("223344")))
		if race.has("ghost") and review.is_empty(): draw_circle(_p(race.ghost.x, race.ghost.z), 4, Color(1, 1, 1, 0.85))

		var a: = Vector2(size.x - 28, 28); var wa: = deg_to_rad(float(race.twd))
		if not review.is_empty():
			var tw: PackedFloat32Array = review.twd;wa = deg_to_rad(tw[clampi(int((review_t - float(review.rc0)) / float(review.dt)), 0, tw.size() - 1)])
		var sv: = Vector2(sin(wa), - cos(wa))
		draw_line(a + sv * 15, a - sv * 15, INK, 2.5, true)
		var hd: = a - sv * 17; var bs: = a - sv * 5; var pp: = Vector2( - sv.y, sv.x)
		draw_colored_polygon(PackedVector2Array([hd, bs + pp * 6, bs - pp * 6]), INK);_txt(a + Vector2(0, 20), "wind", 11, INK, 1, true)
	if mode != "preview":
		var nm: = 10.0 if span > 30000 else (1.0 if span > 8000 else 0.25); var px: = nm * 1852.0 * sc
		draw_rect(Rect2(size.x - 14 - px, size.y - 16, px, 2.5), INK)
		_txt(Vector2(size.x - 14, size.y - 36), (("%.2f" % nm) if nm < 1 else ("%.0f" % nm)) + " nm", 12, INK, 2, true)
	if mode == "mini":
		draw_rect(Rect2(0, 0, size.x, 22), Color(1, 1, 1, 0.72))
		_txt(Vector2(8, 4), "Chart  -  %s or click to enlarge" % Controls.first_key("chart"), 11, Color(0.1, 0.17, 0.23, 0.9))
	elif mode == "big":
		if not review.is_empty(): _txt(Vector2(12, 8), "Race review  -  wheel zoom  -  drag to pan  -  Esc for the results", 13, INK, 0, true)
		else: _txt(Vector2(12, 8), ("Chart  -  wheel zoom  -  drag to pan  -  %s to close" % Controls.first_key("chart")) if follow else ("Chart  -  %s to follow the boat  -  %s to close" % [Controls.first_key("chart_follow"), Controls.first_key("chart")]), 13, INK, 0, true)
		var l: = Vector2(14, size.y - 96)
		draw_rect(Rect2(l.x - 6, l.y - 8, 340, 90), Color(1, 1, 1, 0.9))
		_txt(l, "Depths in metres (chart datum)", 13, INK, 0, true)
		var labs: = ["0-2", "2-5", "5-10", "10-20", "20-50", "50+"]
		for i in 6:
			draw_rect(Rect2(l.x + i * 52, l.y + 22, 50, 14), FILL[i]);_txt(Vector2(l.x + i * 52 + 2, l.y + 38), labs[i], 12, INK)
		_txt(Vector2(l.x, l.y + 58), "NOAA ENC - NOAA NCEI - NYSDEC multibeam - grey = estimated", 11, Color("4a5a68"))
		var mp: = get_local_mouse_position()
		if Rect2(Vector2.ZERO, size).has_point(mp) and not dragging:
			var d: Dictionary = game.depth_info(cx + (mp.x - size.x / 2) / sc, cz + (mp.y - size.y / 2) / sc)
			var t: String = d.text; var bw: = maxf(T.bold.get_string_size(t, HORIZONTAL_ALIGNMENT_LEFT, -1, 15).x, 210.0) + 20
			var b: = mp + Vector2(16, -46)
			if b.x + bw > size.x: b.x = mp.x - bw - 16
			if b.y < 4: b.y = mp.y + 20
			draw_rect(Rect2(b, Vector2(bw, 48)), Color(0.04, 0.09, 0.13, 0.9))
			_txt(b + Vector2(10, 4), t, 15, Color.WHITE, 0, true);_txt(b + Vector2(10, 26), d.pos, 12, T.DIM)
	draw_rect(Rect2(Vector2.ZERO, size), Color(0.04, 0.09, 0.13, 0.9), false, 3.0)
