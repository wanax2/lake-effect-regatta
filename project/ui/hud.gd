extends Control



const T: = preload("res://ui/theme.gd")
const Controls: = preload("res://ui/controls.gd")
const K: = 1.22
var h: = {}
var show_help: = true
var dial_pos: = Vector2.ZERO
var big_chart: = false
var _boxes: = {}
# What the mouse can use on the trim panel, rebuilt with every draw: {rect, kind, index, track}. kind "bar" and
# "control" are sliders (track = the bar itself), "action" is a button (index = the action name).
var hits: Array = []
var hover: = -1

func _ready() -> void :
	mouse_filter = Control.MOUSE_FILTER_IGNORE;set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)

func set_data(d: Dictionary) -> void :
	h = d;queue_redraw()

func _box(r: Rect2, col: Color, radius: = 8.0) -> void :
	var key: = "%s|%d" % [col.to_html(), int(radius)]
	if not _boxes.has(key): _boxes[key] = T.box(col, int(radius), Color(0, 0, 0, 0), 0, 0)
	draw_style_box(_boxes[key], r)

func _txt(x: float, y: float, s: String, size: float, col: Color, align: = 0, is_bold: = false) -> float:
	var f: Font = T.bold if is_bold else T.font; var fs: = int(round(size * K))
	var w: = f.get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x
	var px: = x - (w * 0.5 if align == 1 else (w if align == 2 else 0.0))
	draw_string(f, Vector2(px, y + f.get_ascent(fs)), s, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, col)
	return w

func _tw(s: String, size: float, is_bold: = false) -> float:
	return (T.bold if is_bold else T.font).get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, int(round(size * K))).x

func _lvl(i: int) -> Color:
	return [T.TXT, T.GOOD, T.WARN, T.BAD][clampi(i, 0, 3)]

func _draw() -> void :
	hits.clear()
	if h.is_empty(): return
	var W: = size.x; var H: = size.y
	_instruments(W)
	if float(h.warp) > 1.0: _txt(16 * K, 14 * K, "x%d" % int(h.warp), 30, T.ACC, 0, true)
	_trim_panel(H)
	_race_box(W)
	_messages(W)
	if String(h.weather) != "":
		var ww: = _tw(h.weather, 12) + 20 * K
		_box(Rect2(14 * K, 80 * K, ww, 24 * K), Color(0.04, 0.09, 0.13, 0.55), 6);_txt(24 * K, 84 * K, h.weather, 12, Color(1, 1, 1, 0.9))
	if not big_chart:
		_dial(dial_pos, 70 * K)
		if String(h.coach) != "":
			var s: String = "Coach: " + String(h.coach); var w: = _tw(s, 15, true) + 30 * K; var cy: = H - 68 * K
			_box(Rect2((W - w) / 2, cy, w, 32 * K), Color(0.04, 0.09, 0.13, 0.85), 7);draw_rect(Rect2((W - w) / 2, cy + 4, 4 * K, 32 * K - 8), T.BLUE)
			_txt(W / 2, cy + 7 * K, s, 15, T.TXT, 1, true)
		if show_help:
			_txt(W / 2, H - 24 * K, Controls.hint_line(), 11, Color(1, 1, 1, 0.7), 1)

func _instruments(W: float) -> void :
	var twa: float = h.twa; var dep: float = h.depth
	var surf: bool = h.get("surf", false)
	var ins: = [["SURFING" if surf else "BOAT SPEED", "%.1f" % h.speed, "kn", T.GOOD if surf else T.TXT], ["TARGET", "%.0f" % h.target_pct, "%", T.TXT], [h.vmg_label, "%.1f" % h.vmg, "kn", T.TXT], 
		["HEADING", h.heading, "deg", T.TXT], ["TWA", "%.0f" % abs(twa), "S" if twa >= 0 else "P", T.GOOD if twa >= 0 else T.BAD], 
		["TWS", "%.1f" % h.tws, "kn", T.TXT], ["HEEL", "%.0f" % h.heel, "deg", T.TXT], 
		["DEPTH", ("%.1f" % dep if dep < 10 else "%.0f" % dep) if dep > 0 else "-", "m", T.BAD if h.shoal else T.TXT]]
	var iw: = 108 * K; var ih: = 58 * K; var gap: = 6 * K; var tot: = 8 * iw + 7 * gap
	if tot > W - 20 * K: iw = (W - 20 * K - 7 * gap) / 8;tot = 8 * iw + 7 * gap
	var ix: = (W - tot) / 2; var iy: = 12 * K
	for i in 8:
		var r: = Rect2(ix + i * (iw + gap), iy, iw, ih)
		_box(r, T.PANEL2, 8)
		_txt(r.position.x + 9 * K, r.position.y + 6 * K, ins[i][0], 10, T.DIM, 0, true)
		var vw: = _txt(r.position.x + 9 * K, r.position.y + 21 * K, ins[i][1], 23, ins[i][3], 0, true)
		_txt(r.position.x + 13 * K + vw, r.position.y + 33 * K, ins[i][2], 11, T.DIM)

func _tell(x: float, y: float, d: Dictionary) -> void :
	var a: float = d.alpha; var active: bool = d.active; var eased: bool = d.eased
	var bx: = x + 6 * K; var by: = y - 2 * K; var hgt: = 34 * K
	draw_line(Vector2(bx, by), Vector2(bx + 4 * K, by + hgt), Color("cdd7df") if active else T.LINE, 2 * K, true)
	var tt: float = h.time
	for k in 2:
		var ly: = by + hgt * (0.3 + 0.42 * k); var lx: = bx + 4 * K * (0.3 + 0.42 * k); var al: = a - k * 2.5
		for sd in [-1, 1]:
			var lift: float = clampf((6.0 - al) / 6.0, 0, 1) if sd < 0 else 0.0
			var stall: float = clampf((al - 20.0) / 10.0, 0, 1) if sd > 0 else 0.0
			if not active: lift = 0.0;stall = 0.0
			if eased: stall = 0.6
			var wig: = sin(tt * 14.0 + k * 2 + sd) * (0.15 + 0.85 * maxf(lift, stall))
			var L: = 22 * K; var ang: float = ( - lift * 1.3 + wig * 0.4) if sd < 0 else (stall * 1.9 + wig * 0.5)
			var yy: float = ly + sd * 3 * K
			var p1: = Vector2(lx + L * 0.5 * cos(ang * 0.5), yy + L * 0.5 * sin(ang * 0.5)); var p2: = p1 + Vector2(L * 0.5 * cos(ang), L * 0.5 * sin(ang))
			var rc: Color = T.LINE if not active else (Color("d0262b") if sd < 0 else Color("1f9d4c"))
			draw_polyline(PackedVector2Array([Vector2(lx, yy), p1, p2]), rc, 2.2 * K, true)
	_txt(x + 60 * K, y + 2 * K, d.name, 10, T.DIM, 1, true)
	_txt(x + 60 * K, y + 15 * K, d.state, 11, T.LINE if not active else _lvl(int(d.level)), 1, true)
	# what to do about it, in two words (the red streamer is the windward one, the green the leeward)
	var todo: String = {"LUFF": "sheet in", "LIGHT": "in a touch", "TIGHT": "ease a touch", "STALL": "ease out", "EASED": "right out"}.get(String(d.state), "")
	if active and todo != "": _txt(x + 60 * K, y + 29 * K, todo, 9, T.DIM, 1, false)

func hit_at(p: Vector2) -> Dictionary:
	for k in hits:
		var r: Rect2 = k.rect
		if r.has_point(p): return k
	return {}

func _chip(cx: float, y: float, t: String, on: bool, oc: = T.ACC, act: = "") -> float:
	var w: = _tw(t, 11, true) + 16 * K
	if act != "": hits.append({"rect": Rect2(cx, y - 2 * K, w, 26 * K), "kind": "action", "index": act})
	_box(Rect2(cx, y, w, 22 * K), oc if on else T.LINE, 11 * K);_txt(cx + w / 2, y + 4 * K, t, 11, T.INK if on else T.DIM, 1, true)
	return cx + w + 6 * K

func _trim_panel(H: float) -> void :
	var tells: Array = h.tells; var bars: Array = h.bars; var ctl: Array = h.controls
	var ctl_rows: = int(ceil(ctl.size() / 2.0)); var flags: = bool(h.capsized) or bool(h.aground) or bool(h.kite_up)
	var pw: = 300 * K; var ph: = (64 + bars.size() * 24 + 34 + 28 + ctl_rows * 19 + (30 if flags else 6) + 14) * K
	var px: = 16 * K; var py: = H - ph - 16 * K
	_box(Rect2(px, py, pw, ph), T.PANEL2, 10)
	var y: = py + 10 * K
	_txt(px + 12 * K, y, "TELL-TALES", 10, T.DIM, 0, true)
	_txt(px + 100 * K, y, "red: windward", 9, Color("e0555a"), 0, false);_txt(px + 190 * K, y, "green: leeward", 9, Color("3fbf6f"), 0, false)
	y += 20 * K
	for i in tells.size(): _tell(px + 14 * K + i * 92 * K, y, tells[i])
	y += 44 * K
	var cols: = [Color("cdd7df"), T.ACC, T.BLUE, T.BAD]
	for b in bars:
		_txt(px + 12 * K, y, b.name, 12, T.DIM)
		var tr: = Rect2(px + 70 * K, y + 5 * K, 176 * K, 8 * K);_box(tr, T.LINE, 4)
		if float(b.v) > 0.01: _box(Rect2(tr.position, Vector2(tr.size.x * float(b.v), tr.size.y)), cols[int(b.col)], 4)
		var bn: String = String(b.name).to_lower()
		if bn == "main" or bn == "jib" or bn == "hike":
			hits.append({"rect": Rect2(px + 6 * K, y - 2 * K, pw - 12 * K, 22 * K), "kind": "bar", "index": bn, "track": tr})
			draw_circle(Vector2(tr.position.x + tr.size.x * float(b.v), tr.position.y + tr.size.y / 2), 6 * K, Color("f2f5f7"))
		elif bn == "kite": hits.append({"rect": Rect2(px + 6 * K, y - 2 * K, pw - 12 * K, 22 * K), "kind": "action", "index": "kite"})
		_txt(px + pw - 14 * K, y, "%d" % int(round(float(b.v) * 100.0)), 12, T.TXT, 2);y += 24 * K
	y += 4 * K
	var cx: = px + 12 * K
	cx = _chip(cx, y, "Auto-trim", h.auto_trim, T.ACC, "autotrim");cx = _chip(cx, y, "Auto-hike", h.auto_hike, T.ACC, "autohike");cx = _chip(cx, y, "Autopilot", h.autopilot, T.ACC, "autopilot")
	y += 30 * K
	var hw: = _txt(px + 12 * K, y + 3 * K, "SAIL CONTROLS", 10, T.DIM, 0, true)
	if ctl.size() > 0:
		var ax: = _chip(px + 20 * K + hw, y - 1 * K, "Auto", not h.manual_controls, T.ACC, "ctl_auto")
		_txt(ax + 2 * K, y + 3 * K, "drag, or %s %s  %s %s" % [Controls.first_key("ctl_prev"), Controls.first_key("ctl_next"), Controls.first_key("ctl_ease"), Controls.first_key("ctl_pull")], 10, T.DIM)
	y += 26 * K
	var col_w: = (pw - 24 * K) / 2
	for i in ctl.size():
		var c: Dictionary = ctl[i]; var x: = px + 12 * K + (i % 2) * col_w; var yy: = y + (i / 2) * 19 * K
		if c.sel: _box(Rect2(x - 4 * K, yy - 1 * K, col_w - 4 * K, 18 * K), Color(0.95, 0.63, 0.24, 0.22), 4)
		_txt(x, yy, c.name, 11, T.ACC if c.sel else T.TXT)
		var tr: = Rect2(x + 76 * K, yy + 6 * K, col_w - 90 * K, 6 * K);_box(tr, T.LINE, 3)
		var v: float = clampf(float(c.v), 0, 1)
		if c.centred:
			var mid: = tr.position.x + tr.size.x / 2; var e: = tr.position.x + tr.size.x * v
			draw_rect(Rect2(minf(mid, e), tr.position.y, absf(e - mid) + 1, tr.size.y), T.ACC);draw_rect(Rect2(mid - 0.5, tr.position.y - 2 * K, 1.5, tr.size.y + 4 * K), T.TXT)
		elif v > 0.02: _box(Rect2(tr.position, Vector2(tr.size.x * v, tr.size.y)), T.ACC, 3)
		draw_circle(Vector2(tr.position.x + tr.size.x * v, tr.position.y + tr.size.y / 2), 5 * K, Color("f2f5f7"))
		hits.append({"rect": Rect2(x - 4 * K, yy - 1 * K, col_w - 4 * K, 18 * K), "kind": "control", "index": i, "track": tr})
	y += ctl_rows * 19 * K + 6 * K
	cx = px + 12 * K
	if h.capsized: cx = _chip(cx, y, "Capsized - press R", true, T.BAD)
	if h.aground: cx = _chip(cx, y, "Aground", true, T.WARN)
	if h.kite_up: cx = _chip(cx, y, "Spinnaker", true, T.BLUE, "kite")

func _flag(x: float, y: float, w: float, hh: float, f: String) -> void :
	var bl: = Color("1d4fa0"); var ye: = Color("f2c200"); var rd: = Color("c8102e"); var wh: = Color.WHITE; var bk: = Color("111111")
	draw_rect(Rect2(x - 1, y - 1, w + 2, hh + 2), Color(0, 0, 0, 0.5))
	match f:
		"P": draw_rect(Rect2(x, y, w, hh), bl);draw_rect(Rect2(x + w * 0.3, y + hh * 0.3, w * 0.4, hh * 0.4), wh)
		"I": draw_rect(Rect2(x, y, w, hh), ye);draw_circle(Vector2(x + w / 2, y + hh / 2), hh * 0.28, bk)
		"Z":
			draw_rect(Rect2(x, y, w / 2, hh / 2), bk);draw_rect(Rect2(x + w / 2, y, w / 2, hh / 2), ye);draw_rect(Rect2(x, y + hh / 2, w / 2, hh / 2), bl);draw_rect(Rect2(x + w / 2, y + hh / 2, w / 2, hh / 2), rd)
		"U":
			draw_rect(Rect2(x, y, w / 2, hh / 2), rd);draw_rect(Rect2(x + w / 2, y, w / 2, hh / 2), wh);draw_rect(Rect2(x, y + hh / 2, w / 2, hh / 2), wh);draw_rect(Rect2(x + w / 2, y + hh / 2, w / 2, hh / 2), rd)
		"black": draw_rect(Rect2(x, y, w, hh), bk)
		"X": draw_rect(Rect2(x, y, w, hh), wh);draw_rect(Rect2(x + w * 0.4, y, w * 0.2, hh), bl);draw_rect(Rect2(x, y + hh * 0.4, w, hh * 0.2), bl)
		"FS": draw_rect(Rect2(x, y, w, hh), ye);draw_rect(Rect2(x + w * 0.25, y + hh * 0.25, w * 0.5, hh * 0.5), bl)
		"C":
			for k in 5: draw_rect(Rect2(x, y + hh * k / 5.0, w, hh / 5.0), bl if (k == 0 or k == 4) else (rd if k == 2 else wh))
		"S": draw_rect(Rect2(x, y, w, hh), wh);draw_rect(Rect2(x + w * 0.3, y + hh * 0.3, w * 0.4, hh * 0.4), bl)
		"blue": draw_rect(Rect2(x, y, w, hh), bl)
		_: draw_rect(Rect2(x, y, w, hh), Color("e86a17"));_txt(x + w / 2, y + hh * 0.12, "CL", 8, wh, 1, true)

func _race_box(W: float) -> void :
	var pw: = 310 * K; var px: = W - pw - 16 * K; var py: = 82 * K; var x: = px + 14 * K; var y: = py + 10 * K
	if h.has_course:
		var rows: Array = h.leaderboard
		var ph: = (100 + rows.size() * 22 + (10 if rows.size() > 0 else 0) + (22 if h.has("ghost") else 0) + (22 if h.has("penalty") else 0)) * K
		_box(Rect2(px, py, pw, ph), T.PANEL2, 10)
		_txt(x, y, h.clock_text, 30, T.ACC if float(h.clock) < 0 else T.TXT, 0, true)
		var fx: = px + pw - 12 * K; var flags: Array = h.flags
		for i in range(flags.size() - 1, -1, -1):
			fx -= 18 * K * 1.4 + 5;_flag(fx, py + 16 * K, 18 * K * 1.4, 18 * K, flags[i])
		y += 42 * K
		_txt(x, y, h.race_line1, 13.5, [T.TXT, T.GOOD, T.WARN, T.BAD][int(h.race_level)], 0, int(h.race_level) > 0 or float(h.clock) >= 0);y += 20 * K
		_txt(x, y, h.race_line2, 12.5, T.DIM);y += 22 * K
		if h.has("penalty"): _txt(x, y, h.penalty, 13, T.BAD, 0, true);y += 22 * K
		if rows.size() > 0:
			draw_rect(Rect2(x, y, pw - 28 * K, 1), T.LINE);y += 8 * K
			for o in rows:
				var team: int = o.team
				var tc: Color = T.ACC if o.me else (T.TXT if team < 0 else (T.BLUE if team == 0 else T.BAD))
				if o.me: _box(Rect2(x - 6 * K, y - 2 * K, pw - 16 * K, 21 * K), Color(0.95, 0.63, 0.24, 0.16), 4)
				_txt(x, y, str(o.rank), 12, T.DIM);_txt(x + 26 * K, y, o.sail, 12, tc);_txt(x + 104 * K, y, o.name, 12, tc, 0, o.me)
				_txt(px + pw - 14 * K, y, o.status, 12, T.WARN if o.warn else T.DIM, 2);y += 22 * K
		if h.has("ghost"): _txt(x, y, h.ghost, 12, T.BLUE)
	else:
		_box(Rect2(px, py, pw, 112 * K), T.PANEL2, 10)
		_txt(x, y, h.free_title, 22, T.TXT, 0, true);y += 34 * K
		_txt(x, y, h.free_line1, 13, T.DIM);y += 20 * K;_txt(x, y, h.free_line2, 13, T.DIM);y += 20 * K;_txt(x, y, h.free_line3, 12, T.BLUE)

func _messages(W: float) -> void :
	var y: = 84 * K
	for m in h.messages:
		var kind: String = m.kind
		var cc: Color = T.GOOD if kind == "good" else (T.BAD if kind == "penalty" else (T.WARN if kind == "warn" else (T.ACC if kind == "signal" else T.TXT)))
		var w: = _tw(m.text, 15, true) + 30 * K
		_box(Rect2((W - w) / 2, y, w, 32 * K), T.PANEL, 7);draw_rect(Rect2((W - w) / 2, y + 4, 4 * K, 32 * K - 8), cc)
		_txt(W / 2 + 2 * K, y + 7 * K, m.text, 15, T.TXT, 1, true);y += 38 * K

func _dial(c: Vector2, R: float) -> void :
	draw_circle(c, R + 14 * K, T.PANEL2)
	draw_arc(c, R, 0, TAU, 64, Color(0.78, 0.84, 0.88, 0.3), 2 * K, true)
	for a in range(0, 360, 30):
		var r: = deg_to_rad(a); var dv: = Vector2(sin(r), - cos(r));draw_line(c + dv * R * 0.88, c + dv * R, Color(0.78, 0.84, 0.88, 0.3), 2 * K)
	var twa: float = h.twa_rad; var up: float = deg_to_rad(float(h.polar_up))
	var pts: = PackedVector2Array([c])
	for i in 17:
		var ang: = twa - up + 2.0 * up * i / 16.0;pts.append(c + Vector2(sin(ang), - cos(ang)) * R)
	draw_colored_polygon(pts, Color(0.9, 0.28, 0.3, 0.2))
	var hull: = PackedVector2Array()
	for sgn in [1.0, -1.0]:
		for i in 13:
			var k: int = i if sgn > 0 else 12 - i
			var yy: float = -0.42 + k / 12.0 * 0.8
			var w: float = 0.13 * sqrt(clampf((yy + 0.42) / 0.3, 0, 1)) * ((1.0 - (yy - 0.25) * 0.6) if yy > 0.25 else 1.0)
			hull.append(c + Vector2(sgn * maxf(w, 0.004) * R, yy * R))
	draw_colored_polygon(hull, Color("e9eef2"))
	_arrow(c, R, twa, T.ACC, 0.42, 6 * K);_arrow(c, R, float(h.awa), T.BLUE, 0.32, 4 * K)
	var ly: = c.y - R - 34 * K
	_txt(c.x - R - 10 * K, ly, "TWD " + ("%03d" % (int(round(float(h.twd))) % 360)), 12, T.TXT, 0, true)
	draw_rect(Rect2(c.x - 4 * K, ly + 6 * K, 12 * K, 5 * K), T.ACC);_txt(c.x + 12 * K, ly, "true", 10, T.DIM)
	draw_rect(Rect2(c.x + 44 * K, ly + 6 * K, 12 * K, 5 * K), T.BLUE);_txt(c.x + 60 * K, ly, "app", 10, T.DIM)

func _arrow(c: Vector2, R: float, ang: float, col: Color, length: float, w: float) -> void :
	var s: = Vector2(sin(ang), - cos(ang)); var o: = c + s * R; var i: = c + s * R * (1.0 - length); var p: = Vector2( - s.y, s.x)
	draw_line(o, i + s * 12 * K, col, w, true)
	var hd: = i + s * 16 * K
	draw_colored_polygon(PackedVector2Array([i - s * 2 * K, hd + p * 9 * K, hd - p * 9 * K]), col)
