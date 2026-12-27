extends Control




const T: = preload("res://ui/theme.gd")
const Chart: = preload("res://ui/chart.gd")
const Picker: = preload("res://ui/picker.gd")
signal start_requested
signal help_requested
signal school_requested
signal quit_requested
signal settings_changed
signal cfg_changing(key: String)

var game: Object
var settings: Dictionary
var cfg: = {}
var info: = {}
var rows: Array = []
var mode_buttons: = {}
var group_buttons: = {}
var venue_btn: Button
var boat_btn: Button
var picker: Control
var venue_ids: Array = []
var venue_title: Label
var note: Label
var warn: Label
var card_desc: Label
var card_lines: Label
var card_rating: Label
var preview: Control
var go_btn: Button
var tabs: TabContainer
var strip: Control
var live_t: = 0.0
var live: = {}
var boat_ids: Array = []

const DRILLS: = [["headers", "Tack on the headers"], ["slow", "Play the slow swing"], ["persistent", "Sail into the new wind"], ["seabreeze", "Sea breeze: go right"], ["front", "The front"], ["gybe", "Gybe on the lifts"], ["start", "Hit the line at the gun"], ["laylines", "Call the layline"], ["cover", "Cover the boat behind"], ["puffs", "Ride the puffs downwind"], ["finish", "Finish at the favoured end"],
	["sit_port", "Rules: port meets starboard"], ["sit_stbd", "Rules: you are on starboard"], ["sit_windward", "Rules: you are to windward"], ["sit_leeward", "Rules: you are to leeward"],
	["sit_astern", "Rules: catching a boat"], ["sit_portlay", "Rules: port at the windward mark"], ["sit_markin", "Rules: inside at the mark"], ["sit_markout", "Rules: outside at the mark"]]
const PATTERNS: = [[0, "Natural"], [1, "Oscillating, fast"], [2, "Oscillating, slow"], [3, "Sea breeze, veering"], [4, "A front: one big shift"], [5, "Persistent shift"]]
const MODES: = [["buoy", "Buoy"], ["season", "Series"], ["career", "Career"], ["distance", "Distance"], ["trial", "Time trial"], ["drill", "Drills"], ["free", "Free sail"], ["match", "Match"], ["team", "Team"]]
const GROUPS: = [["dinghy", "Dinghies"], ["keelboat", "Keelboats"], ["bigboat", "Big boats"], ["offshore", "Offshore"], ["multihull", "Multihull"]]
const DIRS: = ["Typical for venue", "N (000)", "NE (045)", "E (090)", "SE (135)", "S (180)", "SW (225)", "W (270)", "NW (315)", "Random"]
const HULL_PAINTS: = [[0, "As the class comes"], [0xf7f7f2, "White"], [0xf3e9d2, "Cream"], [0x1b2a4a, "Navy"], [0x5fa8d3, "Sky blue"], [0x0f8b8d, "Teal"], [0x1f7a4d, "Green"], [0xc8102e, "Red"], [0xe8702a, "Orange"], [0xf2c200, "Yellow"], [0x6b2d5c, "Plum"], [0x8a9199, "Grey"], [0x15181c, "Black"]]
const STRIPE_PAINTS: = [[0, "None"], [0xffffff, "White"], [0x1b2a4a, "Navy"], [0x5fa8d3, "Sky blue"], [0x1f7a4d, "Green"], [0xc8102e, "Red"], [0xe8702a, "Orange"], [0xd4a017, "Gold"], [0x15181c, "Black"]]
const TODS: = ["Afternoon", "Morning", "Evening", "Midday", "Sunset", "Night"]
const DAYS: = ["Yesterday", "Today", "Tomorrow", "In 2 days", "In 3 days", "In 4 days", "In 5 days", "In 6 days"]
const PRESETS: = {
	0: {"shadows": 0, "ssr": false, "ssao": false, "volumetrics": false, "msaa": 0, "scale": 0.75, "trees": 0.35, "distance": 0.6}, 
	1: {"shadows": 1, "ssr": false, "ssao": true, "volumetrics": false, "msaa": 1, "scale": 1.0, "trees": 0.7, "distance": 0.8}, 
	2: {"shadows": 2, "ssr": true, "ssao": true, "volumetrics": false, "msaa": 1, "scale": 1.0, "trees": 1.0, "distance": 1.0}, 
	3: {"shadows": 2, "ssr": true, "ssao": true, "volumetrics": true, "msaa": 2, "scale": 1.0, "trees": 1.0, "distance": 1.4}}

static func level(x: float) -> String:
	return "Steady" if x < 0.2 else ("Light" if x < 0.45 else ("Moderate" if x < 0.7 else "Heavy"))

func setup(g: Object, s: Dictionary) -> void :
	game = g;settings = s;info = game.menu_info();cfg = game.get_cfg()
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var center: = CenterContainer.new();center.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);add_child(center)
	var panel: = PanelContainer.new();center.add_child(panel)
	panel.add_theme_stylebox_override("panel", T.box(Color(T.PANEL, 0.76), 14, T.LINE, 1, 22))
	var hb: = HBoxContainer.new();hb.add_theme_constant_override("separation", 36);panel.add_child(hb)
	_left(hb);_right(hb)
	picker = Picker.new();add_child(picker)
	picker.closed.connect( func(): (venue_btn if picker.title.text != "Choose a boat" else boat_btn).grab_focus.call_deferred())
	refresh()
	go_btn.grab_focus.call_deferred()


func _chooser(parent: Control, open_fn: Callable, step_fn: Callable) -> Button:
	var h: = HBoxContainer.new();h.add_theme_constant_override("separation", 5);parent.add_child(h)
	var b: = Button.new();b.size_flags_horizontal = Control.SIZE_EXPAND_FILL;b.alignment = HORIZONTAL_ALIGNMENT_LEFT;b.clip_text = true;b.pressed.connect(open_fn);h.add_child(b)
	b.tooltip_text = "Open the list: search by name or pick a group"
	b.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	var pad: = func():   # keep the text clear of the "choose" tag: a long venue name ends in an ellipsis before it
		for st in ["normal", "hover", "pressed", "focus", "disabled"]:
			var sb: StyleBox = b.get_theme_stylebox(st)
			if sb != null:
				var c: StyleBox = sb.duplicate();c.content_margin_right = 88.0;b.add_theme_stylebox_override(st, c)
	if b.is_inside_tree(): pad.call()
	else: b.ready.connect(pad)
	var tag: = T.label("choose ▾", 13, T.ACC);tag.set_anchors_and_offsets_preset(Control.PRESET_CENTER_RIGHT);tag.position.x -= 76;tag.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	tag.mouse_filter = Control.MOUSE_FILTER_IGNORE;b.add_child(tag);tag.set_anchors_and_offsets_preset(Control.PRESET_CENTER_RIGHT, Control.PRESET_MODE_MINSIZE, 12)
	for d in [-1, 1]:
		var a: = Button.new();a.text = "‹" if d < 0 else "›";a.custom_minimum_size = Vector2(38, 0);a.add_theme_font_size_override("font_size", 18)
		a.tooltip_text = "Previous" if d < 0 else "Next";a.pressed.connect(step_fn.bind(d));h.add_child(a)
	return b


static func region(p: Dictionary) -> String:
	var lake: = String(p.lake); var lat: float = p.lat; var lon: float = p.lon
	if lake in ["Lake Ontario", "Lake Erie"]: return lake
	if lake in ["Cayuga Lake", "Seneca Lake", "Keuka Lake", "Canandaigua Lake", "Skaneateles Lake", "Owasco Lake"]: return "Finger Lakes"
	if lake in ["Lake Michigan", "Lake Huron"]: return "Lakes Michigan and Huron"
	if not p.world or lake in ["Messalonskee Lake"]: return "Other inland lakes"
	if lon > 90.0 or lon < -140.0 and lat < 0.0: return "Asia, Australia, New Zealand"
	if lon < -100.0: return "Pacific coast and Hawaii"
	if lat < 0.0 or lon > -20.0 and lat < 30.0: return "South America and Africa"
	if lon > -20.0: return "Europe"
	if lat < 30.0: return "Florida and the Caribbean"
	return "Atlantic coast and Bermuda"

func _open_venues() -> void :
	var its: = []; var order: = []
	if cfg.mode == "distance":
		for rc in info.races:
			its.append({"id": rc.id, "name": rc.name, "sub": rc.port, "group": rc.lake})
			if not order.has(rc.lake): order.append(rc.lake)
		_pick("Choose a race", its, order, cfg.distanceRace, func(id): _put("distanceRace", id))
	else:
		for p in info.venues:
			var g: = region(p)
			its.append({"id": p.id, "name": p.name, "sub": String(p.place) if g == String(p.lake) else ("%s,  %s" % [p.place, p.lake]).trim_prefix(",  "), "group": g})
		order = ["Lake Ontario", "Lake Erie", "Finger Lakes", "Other inland lakes", "Lakes Michigan and Huron", "Atlantic coast and Bermuda", "Florida and the Caribbean", "Pacific coast and Hawaii", "Europe", "South America and Africa", "Asia, Australia, New Zealand"]
		_pick("Choose a club", its, order, cfg.port, func(id): _put("port", id))

func _open_boats() -> void :
	var its: = []; var order: = []
	for g in GROUPS: order.append(g[1])
	for b in info.boats:
		var gname: = String(b.group)
		for g in GROUPS:
			if g[0] == b.group: gname = g[1]
		its.append({"id": b.id, "name": b.name, "sub": "%.1f m%s" % [float(b.loa), ("   " + String(b.rating).split("   ")[0]) if String(b.rating) != "" else ""], "group": gname})
	_pick("Choose a boat", its, order, cfg.boat, func(id): _put("boat", id))

func _pick(heading: String, its: Array, order: Array, current, done: Callable) -> void :
	for c in picker.picked.get_connections(): picker.picked.disconnect(c.callable)
	picker.picked.connect(done, CONNECT_ONE_SHOT)
	picker.open(heading, its, order, current)

func _step_venue(d: int) -> void :
	var i: = venue_ids.find(cfg.distanceRace if cfg.mode == "distance" else int(cfg.port))
	if venue_ids.is_empty(): return
	_put("distanceRace" if cfg.mode == "distance" else "port", venue_ids[posmod(i + d, venue_ids.size())])

func _step_boat(d: int) -> void :
	var ids: = []
	for b in info.boats: ids.append(b.id)
	_put("boat", ids[posmod(ids.find(cfg.boat) + d, ids.size())])


func _left(hb: HBoxContainer) -> void :
	var v: = VBoxContainer.new();v.custom_minimum_size = Vector2(590, 790);v.add_theme_constant_override("separation", 8);hb.add_child(v)
	v.add_child(T.label("Lake Effect Regatta", 36, T.TXT, true))
	v.add_child(T.label("Sail and race the Great Lakes, the Finger Lakes and harbours round the world", 15, T.DIM))
	var mh: = HBoxContainer.new();mh.add_theme_constant_override("separation", 5);v.add_child(mh)
	var bg: = ButtonGroup.new()
	for m in MODES:
		var b: = Button.new();b.text = m[1];b.toggle_mode = true;b.button_group = bg;b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		b.add_theme_font_size_override("font_size", 14);b.pressed.connect(_put.bind("mode", m[0]));mh.add_child(b);mode_buttons[m[0]] = b
	venue_title = T.label("VENUE", 13, T.DIM, true);v.add_child(venue_title)
	venue_btn = _chooser(v, _open_venues, func(d): _step_venue(d))
	var vh: = HBoxContainer.new();vh.add_theme_constant_override("separation", 14);v.add_child(vh)
	preview = Chart.new();preview.mode = "preview";preview.slot = 2;preview.game = game;preview.custom_minimum_size = Vector2(190, 190);vh.add_child(preview)
	var nv: = VBoxContainer.new();nv.size_flags_horizontal = Control.SIZE_EXPAND_FILL;vh.add_child(nv)
	note = T.label("", 14, T.DIM);note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;note.custom_minimum_size = Vector2(380, 0);nv.add_child(note)
	warn = T.label("", 13, T.WARN);warn.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;nv.add_child(warn)
	v.add_child(T.label("BOAT", 13, T.DIM, true))
	var gh: = HBoxContainer.new();gh.add_theme_constant_override("separation", 5);v.add_child(gh)
	var gg: = ButtonGroup.new()
	for g in GROUPS:
		var b: = Button.new();b.text = g[1];b.toggle_mode = true;b.button_group = gg;b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		b.add_theme_font_size_override("font_size", 14);b.pressed.connect(_group_picked.bind(g[0]));gh.add_child(b);group_buttons[g[0]] = b
	boat_btn = _chooser(v, _open_boats, func(d): _step_boat(d))
	var card: = PanelContainer.new();card.add_theme_stylebox_override("panel", T.box(T.CARD, 10, T.LINE, 1, 14));card.size_flags_vertical = Control.SIZE_EXPAND_FILL;v.add_child(card)
	var cv: = VBoxContainer.new();cv.add_theme_constant_override("separation", 6);card.add_child(cv)
	card_desc = T.label("", 14, T.TXT);card_desc.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;card_desc.size_flags_vertical = Control.SIZE_EXPAND_FILL;cv.add_child(card_desc)
	card_lines = T.label("", 13, T.DIM);cv.add_child(card_lines)
	card_rating = T.label("", 13, T.ACC, true);cv.add_child(card_rating)
	var bh: = HBoxContainer.new();bh.add_theme_constant_override("separation", 10);v.add_child(bh)
	go_btn = Button.new();go_btn.text = "Set sail";go_btn.custom_minimum_size = Vector2(170, 54);go_btn.add_theme_font_size_override("font_size", 20);T.primary(go_btn)
	go_btn.pressed.connect( func(): start_requested.emit());bh.add_child(go_btn)
	var sb: = Button.new();sb.text = "Sailing school";sb.custom_minimum_size = Vector2(160, 54);sb.tooltip_text = "Lessons on how a race works, the right-of-way rules and tactics";sb.pressed.connect( func(): school_requested.emit());bh.add_child(sb)
	var cb: = Button.new();cb.text = "Controls";cb.custom_minimum_size = Vector2(120, 54);cb.pressed.connect( func(): help_requested.emit());bh.add_child(cb)
	var qb: = Button.new();qb.text = "Quit";qb.custom_minimum_size = Vector2(90, 54);qb.pressed.connect( func(): quit_requested.emit());bh.add_child(qb)
	v.add_child(T.label("Enter to start  -  F1 controls  -  F11 full screen  -  gamepad: D-pad and A", 12, T.DIM))


func _right(hb: HBoxContainer) -> void :
	var v: = VBoxContainer.new();v.custom_minimum_size = Vector2(600, 790);hb.add_child(v)
	tabs = TabContainer.new();tabs.size_flags_vertical = Control.SIZE_EXPAND_FILL;v.add_child(tabs)
	var pages: = {}
	for n in ["Conditions", "Race", "Helpers", "My boat", "Graphics", "Audio"]:
		var p: = VBoxContainer.new();p.name = n;p.add_theme_constant_override("separation", 7);tabs.add_child(p);pages[n] = p
	v.add_child(T.label("Depths: NOAA ENC charts, NOAA NCEI Great Lakes bathymetry, NYSDEC Seneca survey", 12, T.DIM))
	var c: VBoxContainer = pages["Conditions"]
	var live_on: = func(): return cfg.liveWx
	var clim_on: = func(): return cfg.climate and not cfg.liveWx
	var custom: = func(): return not cfg.climate and not cfg.liveWx
	_sel(c, "wxsrc", "Weather", [[0, "Custom"], [1, "Monthly climate"], [2, "Live forecast"]])
	_sel(c, "liveDay", "Day", [], live_on);_sel(c, "liveHour", "Start time", [], live_on)
	var months: = []
	for m in info.months: months.append([m.id, m.name])
	_sel(c, "month", "Month", months, func(): return not cfg.liveWx)
	var tods: = []
	for i in TODS.size(): tods.append([i, TODS[i]])
	_sel(c, "tod", "Time of day", tods, func(): return not cfg.liveWx)
	var dirs: = []
	for i in DIRS.size(): dirs.append([i, DIRS[i]])
	_sel(c, "windDir", "Wind direction", dirs, func(): return not cfg.liveWx)
	_slider(c, "tws", "Wind speed", 4, 25, 1, func(x): return "%d kn" % int(x), custom)
	_slider(c, "gust", "Gusts", 0, 1, 0.05, func(x): return level(x), custom)
	_slider(c, "shift", "Wind shifts", 0, 1, 0.05, func(x): return level(x), custom)
	_sel(c, "windPattern", "Shift pattern", PATTERNS, func(): return cfg.mode not in ["free", "distance", "drill"])
	_check(c, "seaBreeze", "Lake / sea breeze")
	_check(c, "front", "A cold front passes", custom)
	_button(c, "New forecast", _new_forecast, clim_on)
	_button(c, "Refresh the forecast", _live_refresh, live_on)
	strip = LiveStrip.new();strip.custom_minimum_size = Vector2(0, 118);strip.hour_picked.connect( func(hr): _put("liveHour", hr));c.add_child(strip)
	rows.append({"node": strip, "kind": "custom", "show": live_on})
	_note(c, "wx", T.TXT);_note(c, "wxhelp", T.DIM, 12)
	var r: VBoxContainer = pages["Race"]
	var racing: = func(): return cfg.mode != "free"
	var fleet: = func(): return cfg.mode in ["buoy", "season", "distance"]
	var buoys: = func(): return cfg.mode != "free" and cfg.mode != "distance"
	var shaped: = func(): return cfg.mode in ["buoy", "season"]
	_note(r, "racehelp", T.DIM)
	_sel(r, "s:view2d", "View", [[false, "3D"], [true, "Tactics (top-down, tilts to 3D)"]])
	_sel(r, "drill", "Drill", DRILLS, func(): return cfg.mode == "drill")
	_sel(r, "teamSize", "Teams", [[2, "2 v 2"], [3, "3 v 3"], [4, "4 v 4"]], func(): return cfg.mode == "team")
	_slider(r, "fleet", "Fleet", 1, 14, 1, func(x): return "%d boats" % int(x), fleet)
	_slider(r, "skill", "Opposition", 0.3, 1, 0.05, func(x): return "Novice" if x < 0.5 else ("Club" if x < 0.8 else ("National" if x < 0.97 else "Olympic")), func(): return cfg.mode not in ["free", "trial"])
	_sel(r, "clen", "Course length", [[0, "Short"], [1, "Medium"], [2, "Long"]], buoys)
	_sel(r, "laps", "Laps", [[1, "1"], [2, "2"], [3, "3"]], func(): return buoys.call() and cfg.mode != "drill")
	_sel(r, "courseType", "Course type", [["wl", "Windward-leeward"], ["wlo", "W-L, offset mark"], ["wlg", "W-L, leeward gate"], ["wlog", "W-L, offset + gate"], ["tri", "Triangle"], ["trap_o", "Trapezoid outer"], ["trap_i", "Trapezoid inner"]], shaped)
	_sel(r, "courseType", "Course type", [["wl", "Windward-leeward"], ["wlg", "W-L, leeward gate"]], func(): return cfg.mode == "match")
	_sel(r, "teamCourse", "Course type", [["dig_n", "Digital N (finish upwind)"], ["dig_s", "Digital S (finish on the reach)"]], func(): return cfg.mode == "team")
	_sel(r, "startFlag", "Start flag", [["P", "P flag"], ["I", "I flag (round an end)"], ["Z", "Z flag (20% penalty)"], ["U", "U flag (UFD)"], ["black", "Black flag (BFD)"]], func(): return cfg.mode in ["buoy", "season", "team"])
	_check(r, "rules", "Racing rules and penalties", racing)
	_check(r, "twoTurns", "Two-turns penalty", func(): return cfg.mode in ["buoy", "season", "distance", "trial"] and not cfg.scp)
	_check(r, "protests", "Protests and a hearing", fleet)
	_check(r, "aiShifts", "AI boats play the wind shifts", func(): return cfg.mode not in ["free", "trial", "drill"])
	_check(r, "scp", "Scoring penalties instead of turns", fleet)
	_check(r, "mixed", "Mixed fleet on handicap (PHRF / Portsmouth)", fleet)
	_sel(r, "crewMode", "Crew", [[0, "Full crew"], [1, "Double-handed"], [2, "Solo"]], func(): return _boat().crewed)
	_slider(r, "seasonRaces", "Races in series", 3, 10, 1, func(x): return "%d" % int(x), func(): return cfg.mode == "season")
	_button(r, "Start a new series", _new_series, func(): return cfg.mode == "season")
	_button(r, "Start the career again", _new_series, func(): return cfg.mode == "career")
	var hp: VBoxContainer = pages["Helpers"]
	for kv in [["aTrim", "Auto-trim sails"], ["aHike", "Auto-hike"], ["aHelm", "Steady helm"], ["aLay", "Laylines on the chart"]]: _check(hp, kv[0], kv[1])
	hp.add_child(HSeparator.new());hp.add_child(T.label("AI HELP FOR YOUR BOAT", 13, T.ACC, true))
	for kv in [["aiWatch", "AI sails my boat (watch; press O to take the helm)"], ["aiSteer", "AI steers to the best angles (you call the tacks)"], 
		["aiTactics", "AI tactics: it picks the tacks, gybes and laylines"], ["aiStart", "AI handles the start, then hands over"], ["coach", "Coach hints on screen"]]: _check(hp, kv[0], kv[1])
	hp.add_child(HSeparator.new());_check(hp, "s:key_hints", "Show the key hints along the bottom")
	var mb: VBoxContainer = pages["My boat"]
	_sel(mb, "hullPaint", "Hull colour", HULL_PAINTS)
	_sel(mb, "stripePaint", "Stripe", STRIPE_PAINTS)
	_text(mb, "boatName", "Name", "none  -  type a name and press Enter")
	_note(mb, "paint", T.DIM, 13)
	var g: VBoxContainer = pages["Graphics"]
	_sel(g, "s:preset", "Quality", [[0, "Low (fastest)"], [1, "Medium"], [2, "High"], [3, "Ultra"], [4, "Custom"]])
	_sel(g, "s:shadows", "Shadows", [[0, "Off"], [1, "Medium"], [2, "High"]])
	_sel(g, "s:msaa", "Anti-aliasing", [[0, "Off"], [1, "MSAA 2x"], [2, "MSAA 4x"], [3, "MSAA 8x"]])
	_sel(g, "s:scale", "3D resolution", [[0.5, "50% (fastest)"], [0.75, "75%"], [1.0, "100%"]])
	_check(g, "s:ssr", "Screen-space reflections");_check(g, "s:ssao", "Ambient occlusion");_check(g, "s:volumetrics", "Volumetric fog and light shafts")
	_slider(g, "s:trees", "Trees", 0.1, 1, 0.05, func(x): return "%d%%" % int(round(x * 100)))
	_slider(g, "s:distance", "View distance", 0.4, 1.6, 0.1, func(x): return "%d%%" % int(round(x * 100)))
	_check(g, "autoQ", "Auto quality: ease off when frames run slow")
	g.add_child(HSeparator.new())
	_check(g, "s:fullscreen", "Full screen (F11)");_check(g, "s:vsync", "Vertical sync")
	_slider(g, "s:ui_scale", "Interface size", 0.8, 1.4, 0.05, func(x): return "%d%%" % int(round(x * 100)))
	_note(g, "gfxhelp", T.DIM, 12)
	var a: VBoxContainer = pages["Audio"]
	for kv in [["s:vol_master", "Master volume"], ["s:vol_ambient", "Wind and water"], ["s:vol_effects", "Signals and effects"]]:
		_slider(a, kv[0], kv[1], 0, 1, 0.05, func(x): return "%d%%" % int(round(x * 100)))
	_note(a, "audiohelp", T.DIM, 12)

func _reg(parent: Control, lab: String) -> HBoxContainer:
	var h: = HBoxContainer.new();h.add_theme_constant_override("separation", 12);parent.add_child(h)
	var l: = T.label(lab, 15);l.custom_minimum_size = Vector2(180, 0);h.add_child(l)
	return h

func _sel(parent: Control, key: String, lab: String, options: Array, vis: = Callable()) -> void :
	var h: = _reg(parent, lab); var o: = OptionButton.new();o.size_flags_horizontal = Control.SIZE_EXPAND_FILL;h.add_child(o)
	for op in options: o.add_item(op[1])
	var row: = {"node": h, "key": key, "kind": "sel", "show": vis, "widget": o, "options": options}
	o.item_selected.connect( func(i): _put(key, row.options[i][0]));rows.append(row)

func _slider(parent: Control, key: String, lab: String, lo: float, hi: float, step: float, fmt: Callable, vis: = Callable()) -> void :
	var h: = _reg(parent, lab); var s: = HSlider.new();s.min_value = lo;s.max_value = hi;s.step = step
	s.size_flags_horizontal = Control.SIZE_EXPAND_FILL;s.size_flags_vertical = Control.SIZE_SHRINK_CENTER;s.custom_minimum_size = Vector2(0, 26);h.add_child(s)
	var vl: = T.label("", 15, T.TXT, true);vl.custom_minimum_size = Vector2(96, 0);vl.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT;h.add_child(vl)
	s.value_changed.connect( func(x): vl.text = fmt.call(x);_put(key, x, false))
	rows.append({"node": h, "key": key, "kind": "slider", "show": vis, "widget": s, "value_label": vl, "fmt": fmt})

func _check(parent: Control, key: String, lab: String, vis: = Callable()) -> void :
	var c: = CheckBox.new();c.text = lab;parent.add_child(c);c.toggled.connect( func(on): _put(key, on))
	rows.append({"node": c, "key": key, "kind": "check", "show": vis, "widget": c})

# A line of text (the boat's name). It is taken when Enter is pressed or the box is left, not on every letter.
func _text(parent: Control, key: String, lab: String, hint: String, vis: = Callable()) -> void :
	var h: = _reg(parent, lab); var e: = LineEdit.new();e.size_flags_horizontal = Control.SIZE_EXPAND_FILL;e.max_length = 18;e.placeholder_text = hint;h.add_child(e)
	e.text_submitted.connect( func(t): _put(key, String(t).strip_edges());e.release_focus())
	e.focus_exited.connect( func(): _put(key, e.text.strip_edges()))
	rows.append({"node": h, "key": key, "kind": "text", "show": vis, "widget": e})

func _button(parent: Control, text: String, action: Callable, vis: = Callable()) -> void :
	var b: = Button.new();b.text = text;b.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN;b.custom_minimum_size = Vector2(220, 0);b.pressed.connect(action);parent.add_child(b)
	rows.append({"node": b, "kind": "custom", "show": vis})

func _note(parent: Control, id: String, col: Color, size: = 14) -> void :
	var l: = T.label("", size, col);l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;l.custom_minimum_size = Vector2(560, 0);parent.add_child(l)
	rows.append({"node": l, "kind": "note", "key": id})

func _new_forecast() -> void :
	game.forecast(true);refresh()

func _live_refresh() -> void :
	game.live_refresh();live_t = 0.0

func _new_series() -> void :
	game.season_reset();refresh()


func _boat() -> Dictionary:
	for b in info.boats:
		if b.id == cfg.boat: return b
	return info.boats[0]

func _val(key: String):
	if key.begins_with("s:"): return settings.get(key.substr(2))
	if key == "wxsrc": return 2 if cfg.liveWx else (1 if cfg.climate else 0)
	return cfg[key]

func _put(key: String, val, redraw: = true) -> void :
	if key.begins_with("s:"):
		var k: = key.substr(2)
		if settings.get(k) == val: return
		settings[k] = val
		if k == "preset" and PRESETS.has(int(val)):
			for pk in PRESETS[int(val)]: settings[pk] = PRESETS[int(val)][pk]
		elif k in ["shadows", "ssr", "ssao", "volumetrics", "msaa", "scale", "trees", "distance"]: settings["preset"] = 4
		settings_changed.emit();redraw = redraw or k in ["shadows", "ssr", "ssao", "volumetrics", "msaa", "scale"]
	elif key == "wxsrc": cfg_changing.emit(key);game.set_cfg({"liveWx": int(val) == 2, "climate": int(val) >= 1})
	elif key == "month": cfg_changing.emit("season");game.set_cfg({"season": val})
	else:
		if typeof(cfg.get(key)) == typeof(val) and cfg.get(key) == val: return
		cfg_changing.emit(key);game.set_cfg({key: int(val) if typeof(cfg.get(key)) == TYPE_INT else val})
	cfg = game.get_cfg()
	if redraw: refresh()

func _group_picked(grp: String) -> void :
	if _boat().group == grp: return
	for b in info.boats:
		if b.group == grp: _put("boat", b.id);return

func refresh() -> void :
	cfg = game.get_cfg()
	var dist: bool = cfg.mode == "distance"
	for m in mode_buttons: mode_buttons[m].set_pressed_no_signal(m == cfg.mode)

	venue_title.text = "RACE" if dist else "VENUE"
	venue_ids.clear()
	if dist:
		for rc in info.races:
			venue_ids.append(rc.id)
			if rc.id == cfg.distanceRace: venue_btn.text = "%s   -   %s" % [rc.name, rc.lake]
	else:
		for p in info.venues:
			venue_ids.append(int(p.id))
			if int(p.id) == int(cfg.port): venue_btn.text = "%s   -   %s" % [p.name, p.lake] + ("" if String(p.place) == "" else ",  " + String(p.place))
	note.text = game.season_info().note if cfg.mode in ["season", "career"] else game.venue_note()
	var vp: Dictionary = game.venue_pos()
	if not vp.is_empty():
		preview.route = vp.get("route", PackedVector2Array());preview.marker = Vector2(vp.x, vp.z)
		var c: = Vector2(vp.x, vp.z); var sp: = 14000.0
		if preview.route.size() > 1:
			var r: = Rect2(preview.route[0], Vector2.ZERO)
			for q in preview.route: r = r.expand(q)
			c = r.get_center();sp = maxf(r.size.x, r.size.y) * 1.25 + 4000.0
		if preview.cx != c.x or preview.span != sp: preview.cx = c.x;preview.cz = c.y;preview.span = sp;preview.req_span = 0.0;preview.tex = null;preview.over_key = ""

	var cur: = _boat()
	for gk in group_buttons: group_buttons[gk].set_pressed_no_signal(gk == cur.group)
	boat_btn.text = cur.name
	card_desc.text = cur.desc;card_lines.text = "%s\n%s" % [cur.particulars, cur.rig];card_rating.text = cur.rating;card_rating.visible = String(cur.rating) != ""
	_refresh_live(true)

	for r in rows:
		var node: Control = r.node
		if r.has("show") and (r.show as Callable).is_valid(): node.visible = r.show.call()
		match r.kind:
			"sel":
				var o: OptionButton = r.widget
				if r.key == "liveDay":
					r.options = [];o.clear()
					for i in DAYS.size(): r.options.append([i - 1, DAYS[i]]);o.add_item(DAYS[i] + ("  (%s)" % String(live.date).substr(5) if live.get("ready", false) and i - 1 == int(cfg.liveDay) else ""))
				elif r.key == "liveHour":
					r.options = [];o.clear()
					for hr in 24: r.options.append([hr, "%02d:00" % hr]);o.add_item("%02d:00" % hr + ("  (now)" if live.get("ready", false) and int(cfg.liveDay) == 0 and hr == int(live.get("hour_now", -1)) else ""))
				var cur_v = _val(r.key)
				for i in r.options.size():
					if str(r.options[i][0]) == str(cur_v) or (typeof(cur_v) in [TYPE_INT, TYPE_FLOAT] and typeof(r.options[i][0]) in [TYPE_INT, TYPE_FLOAT] and is_equal_approx(float(r.options[i][0]), float(cur_v))): o.select(i)
			"slider":
				var s: HSlider = r.widget;s.set_value_no_signal(float(_val(r.key)));r.value_label.text = r.fmt.call(float(_val(r.key)))
			"check": (r.widget as CheckBox).set_pressed_no_signal(bool(_val(r.key)))
			"text":
				var e: LineEdit = r.widget
				if not e.has_focus() and e.text != String(_val(r.key)): e.text = String(_val(r.key))
			"note": node.text = _note_text(r.key);node.visible = node.text != ""

func _note_text(id: String) -> String:
	match id:
		"paint": return "Your own boat only: the rest of the fleet keeps its colours. The stripe runs under the gunwale; the name goes across the transom and on both quarters. Match and team races paint the boats in their side's colour."
		"wx":
			if cfg.liveWx:
				if live.get("ready", false): return live.text
				if live.get("state", "") == "loading": return "Fetching the forecast..."
				var f: Dictionary = game.forecast(false)
				return "%s - using the monthly climate instead.%s" % [live.get("error", "No connection"), ("\nClimate forecast - " + f.summary) if f.valid else ""]
			if cfg.climate:
				var f2: Dictionary = game.forecast(false)
				return ("Forecast - " + f2.summary) if f2.valid else "No climate data for this venue: using the sliders."
			return ""
		"wxhelp":
			if int(cfg.get("windPattern", 0)) > 0 and cfg.mode not in ["free", "distance", "drill"]: return "Shift pattern: the wind swings to a set pattern for the whole race (the breeze and fronts are left out); the coach line says when you are lifted or headed only in Drills."
			if cfg.liveWx:
				if live.get("ready", false): return "Weather data by Open-Meteo.com (CC BY 4.0), downloaded %s%s. Only the venue's position is sent. The race follows the forecast hour by hour; hills, shores, puffs and shifts are added on the water. Click an hour to start then." % [live.fetched, " - offline copy" if live.cached else ""]
				return "Weather data by Open-Meteo.com. Only the venue's position is sent."
			if cfg.climate: return "Winds, gusts, fronts, thunderstorms, fog, water temperature and swell are drawn from the venue's real monthly climate. Cold spring water makes light, steady wind and strong lake breezes; warm autumn water under cold air makes it gusty, with November gales."
			return "The lake or sea breeze fills in on warm afternoons and swings the wind onshore near the coast. A front brings a lull, then a sharp shift and a squall, then a steady north-westerly."
		"racehelp":
			match cfg.mode:
				"free": return "Free sail has no race: explore the lake, the charts and the depths."
				"match": return "Match racing: you (yellow) against one boat (blue), umpired. Enter at the port end of the line at the 4-minute signal, then fight for control."
				"trial": return "Time trial: sail the course alone against the clock. Your best run comes back as a ghost."
				"drill": return "Drills: one lap round a short course with a set pattern of wind shifts and a coach boat to race. The coach line tells you when you are lifted or headed; the results show how much of each leg you sailed on the favoured tack."
				"season": return game.season_info().note
				"career": return game.season_info().note
				"team": return "Team racing: two teams, umpired; the lowest combined places win."
			return ""
		"gfxhelp": return "F3 shows the performance overlay. Quality tiers set shadows, reflections, ambient occlusion, anti-aliasing, 3D resolution, tree density and view distance together; change any one for a custom mix."
		"audiohelp": return "All sound is synthesised: wind, water, sails, winches, the committee boat's horns, rain, thunder and fog signals."
	return ""

func _refresh_live(force: bool) -> void :
	if not cfg.liveWx: live = {};return
	var st: Dictionary = game.live_status()
	var changed: bool = force or st.get("state", "") != live.get("state", "") or st.get("index", -9) != live.get("index", -9)
	live = st;strip.set_data(live, int(cfg.liveHour))
	if changed and not force: refresh()

func _process(dt: float) -> void :
	if not visible or game == null: return
	preview.tick({})
	live_t -= dt
	if live_t <= 0.0 and cfg.get("liveWx", false): live_t = 0.5;_refresh_live(false)

func _unhandled_input(ev: InputEvent) -> void :
	if not is_visible_in_tree() or picker.visible: return
	if ev is InputEventKey and ev.pressed and not ev.echo and (ev.keycode == KEY_ENTER or ev.keycode == KEY_KP_ENTER): start_requested.emit();accept_event()
	elif ev is InputEventJoypadButton and ev.pressed and ev.button_index == JOY_BUTTON_START: start_requested.emit();accept_event()
	elif ev is InputEventJoypadButton and ev.pressed and (ev.button_index == JOY_BUTTON_LEFT_SHOULDER or ev.button_index == JOY_BUTTON_RIGHT_SHOULDER):
		tabs.current_tab = posmod(tabs.current_tab + (1 if ev.button_index == JOY_BUTTON_RIGHT_SHOULDER else -1), tabs.get_tab_count())


class LiveStrip extends Control:
	signal hour_picked(h: int)
	var hours: Array = []
	var sel: = 14
	func set_data(d: Dictionary, hour: int) -> void :
		hours = d.get("hours", []) if d.get("ready", false) else [];sel = hour;queue_redraw()
	func _gui_input(ev: InputEvent) -> void :
		if ev is InputEventMouseButton and ev.pressed and ev.button_index == MOUSE_BUTTON_LEFT and hours.size() > 0:
			hour_picked.emit(clampi(int(ev.position.x / (size.x / 24.0)), 0, 23))
	func _draw() -> void :
		if hours.is_empty(): return
		var w: = size.x / 24.0; var hh: = size.y; var base: = hh - 18.0; var mx: = 6.0
		for a in hours: mx = maxf(mx, float(a.gust))
		mx = ceil(mx / 5.0) * 5.0; var bar_h: = hh * 0.5
		draw_style_box(T.box(Color(0.04, 0.09, 0.13, 0.55), 8, Color(0, 0, 0, 0), 0, 0), Rect2(Vector2.ZERO, size))
		for i in hours.size():
			var a: Dictionary = hours[i]; var x: = (i + 0.5) * w
			if i == sel: draw_rect(Rect2(i * w, 0, w, hh), Color(0.95, 0.63, 0.24, 0.25))
			var sy: = 11.0
			if a.thunder: draw_colored_polygon(PackedVector2Array([Vector2(x - 3, sy - 6), Vector2(x + 4, sy - 1), Vector2(x - 1, sy + 7)]), T.WARN)
			elif float(a.cloud) > 0.15: draw_style_box(T.box(Color(0.78, 0.82, 0.85, 0.25 + 0.7 * float(a.cloud)), 4, Color(0, 0, 0, 0), 0, 0), Rect2(x - 6, sy - 4, 12, 8))
			else: draw_circle(Vector2(x, sy), 4, T.WARN if i >= 6 and i <= 19 else Color("8fa3b5"))
			if float(a.rain) > 0.1:
				for k in (3 if float(a.rain) > 2 else (2 if float(a.rain) > 0.6 else 1)): draw_line(Vector2(x - 5 + k * 5, sy + 8), Vector2(x - 7 + k * 5, sy + 14), T.BLUE, 1.5)
			var tws: float = a.tws; var bh: = tws / mx * bar_h; var gh: = float(a.gust) / mx * bar_h
			var wc: Color = Color("6f8ea6") if tws < 6 else (T.GOOD if tws < 16 else (T.ACC if tws < 24 else T.BAD))
			draw_rect(Rect2(x - w * 0.3, base - bh, w * 0.6, bh), wc);draw_rect(Rect2(x - w * 0.3, base - gh, w * 0.6, 2), T.TXT)
			var ar: = deg_to_rad(float(a.twd) + 180.0); var dv: = Vector2(sin(ar), - cos(ar)); var c: = Vector2(x, base - gh - 11); var L: = 7.0
			draw_line(c - dv * L, c + dv * L, T.TXT, 1.5, true)
			var pp: = Vector2( - dv.y, dv.x)
			draw_colored_polygon(PackedVector2Array([c + dv * L, c + dv * L * 0.2 + pp * L * 0.55, c + dv * L * 0.2 - pp * L * 0.55]), T.TXT)
			if i % 3 == 0: draw_string(T.font, Vector2(x - 7, hh - 4), "%02d" % i, HORIZONTAL_ALIGNMENT_LEFT, -1, 11, T.ACC if i == sel else T.DIM)
		draw_string(T.font, Vector2(size.x - 40, 12), "%d kn" % int(mx), HORIZONTAL_ALIGNMENT_LEFT, -1, 11, T.DIM)
