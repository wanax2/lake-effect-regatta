extends Control


const T: = preload("res://ui/theme.gd")
const Controls: = preload("res://ui/controls.gd")
signal action(name: String)
signal bindings_changed

var settings: Dictionary
var dim: ColorRect
var holder: CenterContainer
var capture_action: = ""
var capture_btn: Button
var current: = ""

func _ready() -> void :
	set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);mouse_filter = Control.MOUSE_FILTER_IGNORE
	dim = ColorRect.new();dim.color = Color(0.02, 0.05, 0.08, 0.45);dim.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);add_child(dim)
	holder = CenterContainer.new();holder.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT);add_child(holder)
	visible = false

func close() -> void :
	for c in holder.get_children(): c.queue_free()
	visible = false;current = "";capture_action = ""

func _open(id: String, opaque: = false) -> VBoxContainer:
	close();current = id;visible = true;dim.color = Color("0b1722") if opaque else Color(0.02, 0.05, 0.08, 0.45)
	dim.mouse_filter = Control.MOUSE_FILTER_STOP
	var p: = PanelContainer.new();holder.add_child(p)
	p.add_theme_stylebox_override("panel", T.box(Color(0, 0, 0, 0), 0, Color(0, 0, 0, 0), 0, 0) if opaque else T.box(Color("0b1722f7"), 14, T.LINE, 1, 26))
	var v: = VBoxContainer.new();v.add_theme_constant_override("separation", 10);p.add_child(v)
	return v

func _btn(parent: Control, text: String, act: String, is_primary: = false, w: = 200) -> Button:
	var b: = Button.new();b.text = text;b.custom_minimum_size = Vector2(w, 50);b.pressed.connect( func(): action.emit(act));parent.add_child(b)
	if is_primary: T.primary(b);b.grab_focus.call_deferred()
	return b

func show_boot(msg: String, is_error: = false) -> void :
	var v: = _open("boot", true);v.alignment = BoxContainer.ALIGNMENT_CENTER
	var t: = T.label("Lake Effect Regatta", 54, T.TXT, true);t.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER;v.add_child(t)
	var m: = T.label(msg, 20, T.WARN if is_error else T.DIM);m.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER;m.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;m.custom_minimum_size = Vector2(900, 0);v.add_child(m)
	if is_error:
		var h: = HBoxContainer.new();h.alignment = BoxContainer.ALIGNMENT_CENTER;v.add_child(h);_btn(h, "Quit", "quit", true)

func show_pause() -> void :
	var v: = _open("pause")
	var t: = T.label("Paused", 36, T.TXT, true);t.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER;v.add_child(t)
	var g: = GridContainer.new();g.columns = 2;g.add_theme_constant_override("h_separation", 14);g.add_theme_constant_override("v_separation", 14);v.add_child(g)
	_btn(g, "Resume", "resume", true, 230);_btn(g, "Restart", "restart", false, 230);_btn(g, "Controls", "help", false, 230);_btn(g, "Main menu", "menu", false, 230)

func show_results(r: Dictionary) -> void :
	var v: = _open("results")
	v.add_child(T.label(r.title, 36, T.TXT, true))
	if String(r.sub) != "": v.add_child(T.label(r.sub, 15, T.DIM))
	if String(r.team) != "": v.add_child(T.label(r.team, 16, T.ACC, true))
	if r.has("drill"):
		var dd: Dictionary = r.drill
		v.add_child(T.label(dd.title, 18, T.ACC, true))
		for ln in dd.lines:
			var dl: = T.label(ln, 15, T.TXT);dl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;dl.custom_minimum_size = Vector2(760, 0);v.add_child(dl)
	for ln in r.get("notes", []):
		var nl: = T.label(ln, 14, T.DIM);nl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;nl.custom_minimum_size = Vector2(760, 0);v.add_child(nl)
	var dec: Array = r.decisions
	for k in mini(dec.size(), 3): v.add_child(T.label(dec[k], 14, T.WARN))
	if r.pending: v.add_child(T.label("Protests will be heard when the fleet has finished.", 14, T.DIM))
	var hb: = HBoxContainer.new();hb.add_theme_constant_override("separation", 40);v.add_child(hb)
	var mixed: bool = r.mixed
	var g: = GridContainer.new();g.columns = 7 if mixed else 6;g.add_theme_constant_override("h_separation", 22);g.add_theme_constant_override("v_separation", 5);hb.add_child(g)
	var heads: = ["#", "Sail", "Skipper", "Boat", "Elapsed"] + (["Corrected"] if mixed else []) + ["Points"]
	var plain: bool = r.has("drill") and r.drill.get("plain", false)    # a rules situation: the verdict, no finishing order
	if not plain:
		for hd in heads: g.add_child(T.label(hd, 13, T.DIM, true))
	var rows: Array = [] if plain else r.rows
	for i in mini(rows.size(), 15):
		var q: Dictionary = rows[i]; var me: bool = q.me; var team: int = q.team
		var col: Color = T.ACC if me else T.TXT
		g.add_child(T.label(str(q.place) if int(q.place) > 0 else "-", 15, col, me))
		g.add_child(T.label(q.sail, 15, col if team < 0 else (T.BLUE if team == 0 else T.BAD), me))
		g.add_child(T.label(q.name, 15, col, me));g.add_child(T.label(q.boat, 14, T.DIM))
		g.add_child(T.label(q.elapsed, 15, col, me))
		if mixed: g.add_child(T.label(q.corrected, 15, T.ACC))
		g.add_child(T.label(q.points, 15, T.BAD if String(q.code) != "" else col, me))
	if r.series:
		var sv: = VBoxContainer.new();sv.add_theme_constant_override("separation", 5);hb.add_child(sv)
		sv.add_child(T.label("Series  -  race %d of %d" % [r.series_race, r.series_planned], 13, T.DIM, true))
		var st: Array = r.standings
		for k in mini(st.size(), 15):
			var h: = HBoxContainer.new();sv.add_child(h); var me2: bool = st[k].me
			var nl: = T.label("%d. %s" % [k + 1, st[k].name], 15, T.ACC if me2 else T.TXT, me2);nl.custom_minimum_size = Vector2(190, 0);h.add_child(nl)
			h.add_child(T.label("%d" % int(st[k].points), 15, T.ACC if me2 else T.TXT, me2))
	v.add_child(Control.new())
	var bh: = HBoxContainer.new();bh.add_theme_constant_override("separation", 12);v.add_child(bh)
	_btn(bh, ("Next race" if r.series_more else "New series") if r.series else ("Try it again" if plain else "Race again"), "again", true);_btn(bh, "Review race", "review");_btn(bh, "Keep sailing", "keep");_btn(bh, "Main menu", "menu")

func show_help(s: Dictionary) -> void :
	settings = s
	var v: = _open("help")
	v.add_child(T.label("Controls", 36, T.TXT, true))
	v.add_child(T.label("Click a key to change it, then press the new key (Esc cancels). Drag with the mouse to look around, wheel to zoom.", 14, T.DIM))
	var g: = GridContainer.new();g.columns = 4;g.add_theme_constant_override("h_separation", 18);g.add_theme_constant_override("v_separation", 4);v.add_child(g)
	for a in Controls.ACTIONS:
		var l: = T.label(Controls.ACTIONS[a][0], 14);l.custom_minimum_size = Vector2(290, 0);g.add_child(l)
		var b: = Button.new();b.text = Controls.keys_text(a);b.custom_minimum_size = Vector2(190, 0);b.add_theme_font_size_override("font_size", 13)
		b.add_theme_color_override("font_color", T.ACC);b.add_theme_stylebox_override("normal", T.box(Color("15222e"), 6, T.LINE, 1, 4));b.add_theme_stylebox_override("hover", T.box(Color("24394b"), 6, T.BLUE, 1, 4))
		b.pressed.connect(_begin_capture.bind(a, b));g.add_child(b)
	var pad: = T.label("Gamepad: left stick steer  -  triggers mainsheet (Back + triggers: jib)  -  A tack/gybe  -  B spinnaker  -  X autopilot  -  Y camera  -  LB/RB hike  -  right stick look  -  D-pad up/down warp, left laylines, right gust view  -  Back + D-pad: sail controls  -  left-stick click chart  -  Start pause", 13, T.DIM)
	pad.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;pad.custom_minimum_size = Vector2(1000, 0);v.add_child(pad)
	var rules: = T.label("Racing rules modelled: port/starboard (10), windward/leeward (11), clear astern (12), tacking (13), mark-room (18), taking a penalty (21) and touching a mark (31). After contact, the boat that had to keep clear owes a penalty turn (two with the two-turns option). Over the line at the gun? Dip back below it and start again. Sail controls (vang, cunningham, outhaul, traveller, backstay, jib lead - whichever the class has) shape the sails: pull them on to flatten and depower in a breeze, ease them for power in light air. Dinghies capsize when overpowered: hike harder or ease the main. Watch the depth: a keelboat will run aground on real shoals.", 13, T.DIM)
	rules.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART;rules.custom_minimum_size = Vector2(1000, 0);v.add_child(rules)
	var bh: = HBoxContainer.new();bh.add_theme_constant_override("separation", 12);v.add_child(bh)
	_btn(bh, "Back", "help_back", true, 160)
	var rb: = Button.new();rb.text = "Reset to defaults";rb.custom_minimum_size = Vector2(200, 50);rb.pressed.connect(_reset_bindings);bh.add_child(rb)

func _begin_capture(a: String, b: Button) -> void :
	capture_action = a;capture_btn = b;b.text = "press a key..."

func _reset_bindings() -> void :
	settings["keys"] = {};Controls.apply({});bindings_changed.emit();show_help(settings)

func _input(ev: InputEvent) -> void :
	if capture_action == "" or not (ev is InputEventKey) or not ev.pressed: return
	get_viewport().set_input_as_handled()
	if ev.physical_keycode != KEY_ESCAPE:
		var keys: Dictionary = settings.get("keys", {});keys[capture_action] = [int(ev.physical_keycode)];settings["keys"] = keys
		Controls.apply(keys);bindings_changed.emit()
	capture_btn.text = Controls.keys_text(capture_action);capture_action = ""
